# Metadata: the dual-mode design and the card contract

The player names its tracks from their paths today: the artist is the
first folder under `/music`, the album the second, the title what is left
of the file name. Nothing reads a tag. This document is the design that
brings the tags in, two ways at once:

1. **The transfer software** copies music from an mStream server onto the
   card through mStream's APIs, and writes next to it what it knows about
   each file: the tags, the AutoDJ index and the album thumbnails. It will
   be part of mstream-terminal (Rust).
2. **The on-device scanner** reads the tags of the files the listener
   copied to the card by hand, which no transfer described.

One builder on the device merges both into the library index. A file
reads the same whichever way it reached the card.

**Status: a design, and its first milestones built (2026-10-07, at
cc13597 on `feature/metadata`, from dev with v0.7.0 released).** N1, the
contract kit, is in `lib/core/CardContract*`, `CardContainer`, `CardTags`,
`CardManifest` and `CardAutoDj`, with the shared fixtures of 2.17 in
`test/fixtures/card/` (made by `tools/card_fixtures.py`, a second
implementation, and frozen). N2, `library.idx` v6 and the builder, is in
`lib/core/LibraryIndex`, `LibraryBuilder` and `NameKey`, host-tested
(3.4.4 says what it decided); the firmware builds it from the records
since N10 (v7, with the mood words, since the mood filters' S2: 3.4.3).
N3, the queue's remap through `queue.txt`,
is in `lib/core/QueueRemap` (with `QueueModel::release()`, the exact
trim and `queuetext::read()`'s pre-sized blocks), built into
`QueueStore::remap()` and not flashed. The queue's cap of 5,000 tracks
(the user's answer to U12: 3.5, and docs/QUEUE-MODES.md section 15) is
built the same way. N5, the validation walk, is in `lib/core/CardWalk`,
host-tested on fake FAT trees (3.2.6 says what it decided); N10 and N12
bring it into the firmware. N8, the PSRAM sector cache under FatFs, is in
`lib/core/SectorCache`, checked against a reference model and under ChaN's
FatFs on RAM disks (`test/support/fatfs`, host only), on which
`tools/fatmodel.py` counts a lookup and a walk on N11's card (3.2.7 says
what it measured and decided); N10 installs it. N4, the device's own records and their journals, is
in `lib/core/TagStore`, a power cut tested at every step (3.3.7 says
what it decided). N6, the device's tag reader, is in `lib/core/TagScan`
and `TagRules`, checked field for field against a reference reader
(`tools/tagref`, lofty 0.25 with mStream's rules) on the synthetic parity
corpus of 2.17 item 3 (`test/fixtures/tags`, made by
`tools/tag_corpus.py`), its picture anchors read back, its read budget
and its fuzz passes host-tested (3.3.8 says what it decided); core2
builds with it, and N7 and N10 will call it. N9, the names on screen, is
in `lib/core/TrackCatalog`, `LibraryText` and `UiText`, the Library's and
Now Playing's pages, `SleepTimer`'s `kLoose` and the console's `g`
commands (`TagText`, `app/TagConsole`), host-tested (`test_ui_library`,
`test_sleep_timer`) and built, not flashed; with no records on the card
it names everything as before (3.7 says what it decided). N10, the
firmware glue, wires them in: the boot of 3.2.2 (a matching `library.idx`
loaded, a card with records built from them, only a card with none
walked), the validation walk, the compactions and the scan on one card
worker under N7's scheduler, the sector cache under FatFs, the update step
(on the loop until N12), the transfer's thumbnails, streamed covers and
`device.txt`; its portable parts (`lib/core/LibraryBoot`, `CardRoot`,
`CardJobs`) are host-tested, the rest built for `core2` and `core2-dio` and
not flashed (3.8 says what it decided; 6.3.1 is the device batch's
runbook). N11, a synthetic big card for L0 without the real library, is
`tools/synthcard.py`: about 20,000 tiny tagged MP3, FLAC and Opus stubs in
the shape of the user's library (aggregates only; every name made up),
with its tests in `tools/test_synthcard.py` (the stubs read back by its
own parsers and by the repo's, N6's TagScan among them); the user writes
it to a card (6.3's C2). N12, `lib/core/LibraryUpdate`, makes the boot
decision and the update step one portable state machine, host-tested like
`IdlePolicy`:
the build and the save are card-worker steps, the loop goes on behind a
fence on its readers (Now Playing keeps its track's names, the lists say
"Updating the library…"), the queue and Thumbs' pools are lent to the
build and given back, a power cut at any step leaves a card the next boot
reads whole; built for both firmwares with the Output tab's Library row
and its Rescan tags button, not flashed (3.9). Part 2, the card
contract, is a **PROPOSAL (v1)** for the transfer software, whose own
design is still being worked on in mstream-terminal; it is written so
that side can implement it without reading the player's code, and every
place where that side is undecided says so. Part 3 is the player's side,
designed against the code at cc13597; part 5's tag rules bind both
sides. Part 6 answers the
user's question, "can we start without the Core2?": **yes.** About 21.5-29.5
agent-days of the player's work and all of the terminal's (about 10.5-13.5)
are host-only: portable code under `lib/core` with `pio test -e native`,
firmware glue that compiles without a flash, the shared fixtures. The
Core2 is needed for about 4-7 days of measurement and soak, best done as
one batch when it is free. **Since 2026-10-14 the firmware reads 2.13's
AutoDJ index:** the device's Auto DJ is built (docs/AUTODJ.md;
`device.txt` says `read.mpdj=2` from 0.11.0, 2.15), its join and its
memory part of the update step and the budget (3.4.2, 3.5). The play log
(2.20) is built and ran on the Core2 for 0.14.0 (3.10); **the listening
stats' store** (docs/LISTENING-STATS.md S1, `/.player/stats.bin`) is built
and host-tested; its first build ran on the Core2 in two device rounds
(2026-11-12 UTC), and the second's finding reworked it to a fixed resident
set, the rest merged from the card at each save (that plan's 5.14,
2026-11-16), since 2026-11-17 in internal RAM (at most 2,048 B, 40
records); flashed and device-checked against main's firmware (2026-11-17
to 2026-11-19, the last with main 987216f merged: #63's hole hint, #64's
waits and its 4,095 B malloc limit; the plan's 5.14): 3.11.

**In short:**

- **One owner per file.** The transfer software owns `/.mstream/` and the
  music files its committed ledger lists; the device owns `/.player/`;
  everything else under `/music` is the listener's.
- **One record format, two producers.** Both write per-file tag records
  in one binary format (MPTG): the software in `/.mstream/tags-<gen>.bin`,
  the device in `/.player/tags.bin`. Records hold what the file says;
  what to show is the builder's business (part 5).
- **One builder, per file, one record whole:** a transfer record whose
  size and FAT time still match the card's beats a device record that
  matches, which beats the path. A field the chosen record lacks comes
  from the path, never from the other producer.
- **The software reads the tags from the bytes it wrote**, by the same
  rules mStream's scanner uses (lofty 0.25 and the rust-parser's
  selection). mStream's manifest supplies only what the server alone
  knows: the analysed BPM and key, the audio hash, the ids. Its artist
  and album are server-wide agreed spellings, not the file's.
- **Nothing is believed without a check.** Every file carries CRCs; a
  root file (`manifest.bin`) names the companion files of a commit by
  their size and CRC; written aside, then renamed. A card pulled at any
  moment leaves the last commit readable, and anything invalid counts as
  absent: the device then scans for itself, slower, never wrong.
- **The device stops walking the card at boot.** It loads `library.idx`
  when its inputs match and checks the card in the background. At 20,000
  tracks that is about 1.5-3.5 s to a browsable library, against 89-148 s
  for today's walk at every boot (ESTIMATED).
- **AutoDJ** rides on the same commit: a neighbour index
  (`autodj-<gen>.bin`, MPDJ v2, specified apart in docs/AUTODJ-INDEX.md)
  built by the transfer software from mStream's embeddings, one 512-byte
  slot of similar tracks per track, mapped by path hash. Files without a
  row (the listener's own, tracks not yet embedded) use "random with
  filters" (as built on the Core2, 2026-10-14: such a track never steers,
  and a pick with no anchor's list is drawn at random from the tracks
  that have a row: 2.13.4).

Where the facts come from:

- **The player's code** at cc13597, by file and function. Line numbers
  drift, so they are given only where they help.
- **Two research reports** of 2026-10-06 and 2026-10-07, in the
  scratchpad: `metascan/RESEARCH.md` (the tag scan: the parser prototype
  `metascan/parsing/TagScan.{h,cpp}`, the costs, the MPTG sketch, the
  milestones) and `autodj/RESEARCH.md` (the top-K table, its MPDJ sketch;
  the AutoDJ index research of 2026-10-12/13 superseded it, and
  docs/AUTODJ-INDEX.md Appendix C names it). Their labels are kept:
  **MEASURED** (run, or recorded in the repo's docs and logs), **READ**
  (code or docs), **ESTIMATED** (a model or arithmetic).
  Their library figures are aggregates of the user's library (about
  19,400 playable files in about 2,600 folders, 705 of them directly
  under `/music`); no names.
- **mStream** master 926b97b1 (v6.31.1, schema 78), the version the
  user's server runs; its rust-parser uses lofty 0.25, read at 0.25.1.
- **mstream-terminal** origin/main 2b04dbe (v0.12.1), and the branch
  `claude/gui-mp3-player` (its MP3 Player tab, which flashes firmware).
- **Three design lenses** written for this document (the card contract;
  the device; mStream's API and the terminal), each checked against the
  code above. Where they disagreed, section 9 says what this takes and
  why.
- No device and no SD card were used.

**What the user decided** (2026-10-07):

- Metadata is dual mode, as above. The transfer software lives in
  mstream-terminal and uses mStream's APIs; its design is in progress.
- The tag-scan research's plan and its defaults:
  - **Stage A first:** albums grouped by folder, shown with their tag
    names, tracks ordered by disc and track number, the article sort,
    lengths;
  - **the tag wins for display**; the Folders view stays raw;
  - **Artists** lists folder artists in Stage A (album artists come with
    Stage B's grouping);
  - **an artist's albums newest first**; **no Genres view** for now;
  - **the scan runs on battery and while playing**, yielding to track
    changes and to the UI;
  - **covers:** the folder image first, embedded JPEG as the fallback, no
    PNG or progressive JPEG on the device;
  - **Opus tags** are read;
  - **the transfer software writes per-file tag records**, not a built
    index;
  - the cheap file-name fixes are done (0.7.0: "The" sorts under its next
    word, disc-track and artist-number names, the artist prefix off
    titles).
- The proposal the user saw and did not object to: one owner per file;
  one builder that merges per file; change detection by generation, the
  walk, and size, time and fingerprint; atomic writes; AutoDJ rows keyed
  by path hash, with "random with filters" for files that have none.
- **The user's answers to part 7** (2026-10-07): the device defaults
  stand: a transfer record wins while it still matches (U8); hand-copied
  files show at once with their file names (U11); the scan stops below
  10% battery (U13); a host test may vendor FatFs (U14). U12 is replaced
  by **a cap on the queue, 5,000 tracks** (3.5; built: QUEUE-MODES.md
  section 15). A spare card is ready for N11's synthetic 20k card and
  later tests (U1).
- **AutoDJ's index** (2026-10-13, after the AutoDJ index research's two
  rounds; docs/AUTODJ-INDEX.md replaces 2.13's MPDJ v1 draft, which never
  had a reader):
  - **D1:** 512-byte slots of plain entries, 169 a slot, filled by the
    "long head" (the exact 84 nearest, then 85 evenly spaced down to
    cosine 0.547), the selection's parameters in the header; the engine's
    two-hop fallback for "stay on seed" needs nothing in the file (U15);
  - **D2:** mStream's exact DJ planned now, as cell-ordered codes in a
    later minor version; the read budget relaxed to about 4 card reads a
    pick for AutoDJ's code path; an aggregate-only run on the server's real
    vectors approved, not yet run, so what depends on them is provisional;
  - **D3:** the terminal builds the file now, an mStream bulk-embeddings
    route (A2) maybe later (T8).

**What this design decided** (the defaults didn't say; each is open to
change, and part 7 lists the questions):

- The tag records of the transfer software are read from the card file,
  not taken from the manifest (section 2.7, section 9 item 3).
- Records keep every value a file holds (lists separated by U+001F); the
  display join, the votes and the article rule are the builder's
  (part 5).
- The default card layout drops mStream's vpath, so the device's
  artist/album depths hold (section 2.8.6).
- The transfer thumbnail's source follows the user's folder-first rule,
  so it can come first on the device; a cover the listener adds by hand
  still wins (section 2.14).

---

## 1. The dual-mode model

### 1.1 Who writes what

```
  mStream server
      |  sync/manifest, metadata/batch, /media, /transcode,
      |  /album-art, discovery/local/embeddings
      v
  transfer software (mstream-terminal, on a PC; later the device's WiFi sync)
      |  writes music files it owns, and /.mstream/
      v
  +--------------------------- the SD card (FAT32, MBR) ---------------------------+
  |  /music/...    audio and images: the software's files and the listener's own   |
  |  /.mstream/    manifest.bin -> tags-<gen>.bin, autodj-<gen>.bin, thumbs/        |
  |  /.player/     device.txt, tags.bin, library.idx, queue.txt, playlists/, ...   |
  +--------------------------------------------------------------------------------+
      ^  the listener's PC: copies files under /music by hand
      |
  Core2:  walk /music --> scanner (only files no record covers) --> /.player/tags.bin
          builder( transfer records T + device records D + the walk + the names )
              --> /.player/library.idx --> the Library, Now Playing, the queue
```

- **The transfer software** writes its music files, the per-file records
  (tags and its ledger), the AutoDJ index and the album thumbnails, all
  under one commit (section 2.5). Its records cover exactly the files it
  wrote.
- **The device** reads `/.mstream/` and never writes it (except, later,
  as the WiFi sync agent, which follows the same protocol: section
  2.12.4). It scans the files no fresh record covers, and keeps its own
  records in `/.player/tags.bin`.
- **The listener** can do anything to the card on a PC: add an album,
  retag a file, delete `/.mstream` or `/.player`. Both sides must survive
  it.

### 1.2 What each card looks like to the device

| The card | Records | What the device does |
|---|---|---|
| Filled by the transfer software only | T covers every file | No scan. A build from T after each transfer, a background walk to confirm. |
| Filled by hand only (a card reader, no software) | none | Today's walk once into a path-named index, then the scan in the background; the names improve as it goes. |
| Both: a transfer, plus albums the listener added | T for the software's files, D for the rest | The scan reads only the listener's files. |
| A software file the listener retagged on a PC | T no longer matches (size or time changed) | The scan reads it and D wins; the next transfer leaves the file alone, drops it from its ledger and reports it (section 2.10.2). |
| `/.mstream` deleted by the listener | none from T | The scan reads everything the old T covered. |
| `/.player` deleted | T still valid | A build from T; the listener's files are scanned again. |
| Damaged or newer-format `/.mstream` files | T absent | As if no transfer had happened. |

### 1.3 The invariants

1. **One owner per file** (section 2.11). Nobody writes a file it doesn't
   own; the software deletes only files its committed ledger lists *and*
   that still match it.
2. **One record per file, whole.** The builder takes one producer's record
   for a file, and fills its gaps from the path, never from the other
   producer. A file's names come from one place.
3. **Records describe the file, not the library.** The transfer record is
   what the reference rules read from the card file (part 5), the device
   record what the device reads from the same bytes by the same rules.
   Votes, joins and sorting happen once, in the builder.
4. **Nothing is believed on its word.** Sizes, FAT times, CRCs and
   generations are checked; a file that fails is absent, never an error
   the listener must clear.
5. **Every producer records every field it can read**, even fields
   today's index doesn't use. A new index field is then a rebuild
   (seconds), not a rescan (minutes).

---

## 2. The card contract (PROPOSED, v1)

What the transfer software and the player keep on the SD card, byte for
byte, so two independent implementations agree: the transfer software in
mstream-terminal (Rust) and the Core2 firmware (C++). The transfer
software's design is still being worked on: this is a proposal for it to
adopt or answer, not a description of shipped code. Section 2.17's
fixtures and 2.18's vectors are what make "agree" testable without a
device.

### 2.1 Who, and the words used

- **The software** is the transfer software in mstream-terminal. A future
  WiFi sync on the device takes the same role and follows the same rules
  (section 2.12.4).
- **The device** is the player's firmware.
- **The listener** is the person who owns the card.
- **T** is the transfer software's tags file of the current commit; **D**
  is the device's own (`/.player/tags.bin`); **the walk** is the device's
  listing of `/music`.
- MUST, SHOULD and MAY are used as in RFC 2119. "Reader" and "writer" mean
  any implementation on either side.

### 2.2 The card at a glance

The card is FAT32 (or FAT16) on an MBR partition: the firmware's FatFs is
built without exFAT and without GPT (`lib/core/CardFormat`). The tree:

```
/                               the volume root
├─ music/                       the library: audio and images, up to 8 folder levels
│   └─ Artist/Album/01 - Title.mp3
├─ .mstream/                    OWNED BY THE SOFTWARE
│   ├─ manifest.bin             MSMF: the commit point (a few KB)
│   ├─ manifest.tmp             only while a commit is being written
│   ├─ tags-<gen>.bin           MPTG, source 2: the tag records and the ledger
│   ├─ autodj-<gen>.bin         MPDJ v2: the AutoDJ index (optional; docs/AUTODJ-INDEX.md)
│   ├─ waves-<gen>.bin          MPWF v1: the waveform index (optional; docs/WAVEFORM-INDEX.md)
│   ├─ pending.bin              MSPD: an unfinished run's plan (only while one is; written through pending.tmp)
│   ├─ stage/<8 hex>.tmp        files being downloaded
│   ├─ thumbs/<h>/<8 HEX>.565   MPTH v1: album thumbnails
│   ├─ state.json               the software's private state: the card's settings (2.12.7)
│   ├─ resume.json              the partial downloads kept for a later run (2.12.8)
│   ├─ resume/<8 hex>.part      those partials
│   ├─ run.lock                 a run is writing the card (informational; 2.12.7)
│   └─ (any other name)         the software's private files (2.12.7); the device ignores them
└─ .player/                     OWNED BY THE DEVICE
    ├─ device.txt               what this firmware reads (the software reads it)
    ├─ tags.bin                 MPTG, source 1: the device's records
    ├─ plays.jnl, plays.1.jnl   MPPL: the play log (2.20; the software reads it)
    ├─ playlists/<8 hex>.txt    this player's playlists, a file each (device-owned: 2.12.6)
    └─ tags.jnl, walk.jnl, library.idx, queue.txt, opus.idx, thumbs/ ...
                                device-internal; may change in any firmware
```

- `<gen>` is the writer's generation as 8 lowercase hex digits
  (`tags-0000002a.bin`).
- File names in `/.mstream/` are lowercase. FAT matches names
  case-insensitively, but writers MUST use these spellings.
- The software MAY keep private files in `/.mstream/` under names this
  contract doesn't define as its own files: its settings and state in
  `state.json`, and the other names of 2.12.7 (part 7, T3). Their names,
  how they are written and when they are read are 2.12.7's. The device
  never reads them.
- The device's library walk starts at `/music`. It never sees `/.mstream`
  or `/.player`, and it skips every name under `/music` that starts with
  a dot (`src/storage/LocalStorage.cpp`, `walk()`).

**A card the player formats** (firmware 0.14.0; docs/HOST-STATUS.md,
"@format"). The listener can have the player format a card: one that
isn't FAT32 or can't be read, from the player's own no-card screen, or
any card when the software asks with `@format`, which only brings up the
player's question; the listener confirms it there, twice (a tap, then a
2 s hold). The software
never formats a card through the player otherwise. The card it leaves
(`lib/core/CardMkfs`, host-tested on ChaN's FatFs as the Core2 builds
it), which the software MAY rely on:

- Sector 0 is an MBR with one primary partition, type 0x0C (FAT32,
  LBA), from sector 8192 (4 MiB) to the card's last sector; the sectors
  between, and the card's last 64, are zero (nothing of a GPT is left).
- The partition is FAT32: 512-byte sectors, 2 FATs, 32 KB clusters on a
  card of 2.16 GB or more (on a smaller one the largest cluster that
  leaves FAT32 its 65,526), the data area from a 4 MiB boundary; the
  boot sector's backup at 6, FSINFO at 1 and 7, its free count valid.
- `/music`, empty, and `/.player/device.txt`, the firmware's (2.15), so
  the software reads what the player takes (Opus, `read.mpdj=2`,
  `history=1`) before the card's first boot in a player; nothing else:
  no `/.mstream`, so the software's set-up makes the card's first commit
  (and its `cardId`).
- A new volume serial and disk signature: a card the software knew is
  another card after it (its `/.mstream`, and the `cardId` in it, are
  gone).

### 2.3 Conventions shared by every file

#### 2.3.1 Bytes

- Every integer is **little-endian** and unsigned unless written `iNN`.
- **Identifiers come in two kinds,** and each is stored one way only:
  - **Computed as integers:** the FNV-1a 64 values (path hashes, qfp,
    artistKey, serverUrlKey and SRVS's parentKey) and the random ids
    (cardId, commitId, runId). Stored as little-endian integers, and
    sorted and compared as unsigned integers: B1F7E69FBD466B59 is the
    bytes `59 6B 46 BD 9F E6 F7 B1`.
  - **Byte strings:** MD5 digests (`hash`, `audio-hash`), the SHA-256
    prefixes (COMP `key`, MPDJ `selectionSig`) and UUIDs
    (`serverInstance`). Stored as their bytes in the order of their
    hex text, RFC 4122 order for a UUID, never parsed into an integer
    (not as a Windows GUID, not as a u64), and compared byte by byte
    (`memcmp`).
- Thumbnail pixels are big-endian RGB565, as the device stores them
  today.
- A fourcc is 4 ASCII bytes in reading order: "MPTG" is the bytes
  `4D 50 54 47`, which reads as the u32 0x4754504D.
- Reserved fields and padding MUST be written as zero and MUST be ignored
  by readers.

#### 2.3.2 Checksum: CRC-32

- CRC-32/ISO-HDLC, as zlib, PNG and Rust's `crc32fast` compute it:
  reflected polynomial 0xEDB88320, initial value 0xFFFFFFFF, final XOR
  0xFFFFFFFF.
- **Check value:** the CRC-32 of the ASCII bytes `123456789` is
  **0xCBF43926**.
- The Ogg CRC in the player's `lib/core/OggPage` is a different CRC and
  MUST NOT be used here.

#### 2.3.3 Path hash: FNV-1a 64

- **The algorithm:** offset basis 0xCBF29CE484222325, prime
  0x00000100000001B3, byte by byte (`h ^= b; h *= prime`, mod 2^64).
- **What it hashes:** the *absolute card path* as UTF-8 bytes: the literal
  `/music`, then `/` and each name.
  - The `/music` prefix is always lowercase, whatever case the card
    stores that folder in.
  - Every name below it is spelled **exactly as the card's directory
    stores it**: the stored UTF-16 long name converted to UTF-8, which is
    what FatFs returns (section 2.8.5).
  - No trailing slash, no NUL.
- **A folder's hash** is the same over its path: `/music` for the root,
  `/music/Artist/Album` for an album.
- **It is the device's hash already.** The device's thumbnail files key on
  the FNV-1a 64 of the cover's card path (`thumbfile::pathHash` over the
  index's `"/music/.../cover.jpg"`), and the Opus open cache uses the same
  function.

| Input | FNV-1a 64 |
|---|---|
| `` (empty) | CBF29CE484222325 |
| `a` | AF63DC4C8601EC8C |
| `/music` | 75DC8A6A38687865 |
| `/music/Artist/Album` | B1F7E69FBD466B59 |
| `/music/Artist/Album/01 - Title.mp3` | DA70B312760188D8 |
| `/music/Café/Album/01 - Title.mp3` (é as NFC, `C3 A9`) | F1B24FC757494F2B |
| the same with é as NFD (`65 CC 81`) | 57017C0CC011BB1B |

The last two rows are why the software records names as the card stores
them: the same text in two normalisation forms has two hashes, and not
every PC lists the stored form unchanged (2.8.5 says how each OS's
listing is brought back to it).

#### 2.3.4 FAT timestamp, and the uniform-skew rule

- **The value:** `fatTime` is a u32, `(fdate << 16) | ftime`: the raw FAT
  directory fields as FatFs's `FILINFO` reports them.
  - fdate: bits 15-9 the year minus 1980, bits 8-5 the month, bits 4-0
    the day.
  - ftime: bits 15-11 the hour, bits 10-5 the minute, bits 4-0 the
    seconds divided by 2.
- **0** means unknown. 0 is also what some tools leave in a directory
  entry, so the two read alike.
- **Invalid stamps:** a stamp is invalid when its month is 0 or above 12,
  its day is 0 or past its month's last day, its hour is 24 or more, its
  minute 60 or more, or its sec2 30 or more.
- **A recorded or observed 0, or an invalid stamp, never matches by
  time:** qfp decides (2.3.5), and the pair is left out of the skew
  histogram below. W is defined only for valid stamps.
- **Example:** 2026-10-07 14:30:42 is **0x5D4773D5**; one hour later is
  0x5D477BD5.

FAT stores local wall-clock time with no time zone, at 2 s resolution.
The device reads the raw fields. A PC's operating system converts them to
and from UTC, so the software MUST turn what the OS reports back into the
raw fields:

- **Windows:** the FAT driver converts with the time zone bias in force *at
  the moment of the call*. Read the modification time, convert it with
  that same current bias (`FileTimeToLocalFileTime`, not a DST-aware
  conversion of the stamp's own date), then encode the fields. This
  recovers the raw fields exactly, before and after a DST change.
- **Linux (vfat):** the kernel applies the mount's `time_offset=` or
  `tz=UTC` option, else the kernel's `sys_tz`. Read the offset the mount
  uses, apply it, then encode.
- **macOS and others:** use the platform's local offset; the skew rule
  below and the fingerprint (2.3.5) cover any error.

Further rules:

- The software MUST read `fatTime` back from the card *after* the file is
  in its final place. It MUST NOT compute it from the source's time: FAT
  rounds, copies may keep or change the time, a rename on FAT keeps it.
- The software MAY set the file's modification time first (to the
  server's `modified`, say); what it records is still the value read back.
- **Every `fatTime` in one tags file MUST come from listings made in one
  run** of the software. It re-lists the card at each run rather than
  copying stamps from the previous ledger, so any conversion error is
  uniform across the file.

**The uniform-skew rule (both sides).**

1. Take the pairs (recorded, observed) of the files in one tags file whose
   sizes match and whose two stamps are both valid and non-zero.
2. Convert each stamp to wall seconds, with no time zone:
   `W = days_since_1980_01_01 × 86400 + hour × 3600 + minute × 60 + 2 × sec2`.
3. Let Δ = W(observed) − W(recorded) for each pair.
4. Let D be the most frequent non-zero Δ (ties: the smaller |D|, then the
   negative one). D is the tags file's **skew** when all of these hold:
   - at least 8 pairs have Δ = D;
   - they are at least half of all the pairs;
   - |D| ≤ 86,400;
   - D is a multiple of 900 (time zones run in quarter hours).
5. Then a file's time matches when its Δ is 0 or D.

The device keeps the skew it found per (cardId, generation, commitId).
The software applies the same rule to its previous ledger at the start of
a run. A non-uniform error (macOS converting each stamp with its own
date's DST, say) falls to the fingerprint: slower, never wrong.

The rule's answer doesn't depend on the order the pairs come in, and an
implementation that counts in bounded memory MUST give the same answer.
The player's (`SkewHistogram`, 2 KB) keeps 256 deltas exactly, and past
256 distinct ones becomes a Misra-Gries summary, which still holds any
delta that half the pairs have; one more pass over the pairs then counts
its candidates exactly (3.2.3). Without that pass it may find no skew
where the rule finds one, never another skew.

#### 2.3.5 Quick fingerprint (qfp)

- **The value:** a u64, the FNV-1a 64 (2.3.3) of three parts in order:
  1. the file's size as a u64, little-endian (8 bytes);
  2. the head: bytes `[0, min(size, 4096))`;
  3. the tail: bytes `[max(4096, size − 4096), size)`, empty when
     size ≤ 4096.
- The head and the tail never overlap. It costs two reads.

| Content | qfp |
|---|---|
| 0 bytes | A8C7F832281A39C5 |
| 100 bytes, byte i = i & 0xFF | B708DC48BA0A842D |
| 4,096 bytes, same pattern | 636A94FE9C19DC15 |
| 5,000 bytes, same pattern | C8E651224ADA889C |
| 10,000 bytes, same pattern | F17B194EF7F5F338 |

**What it is for:** confirming a file whose size matches and whose time
doesn't (a non-uniform skew, a recovery after a pulled card); the
software's optional deep check; a device "Verify card" command. It
catches a retag at either end of the file, not one in the middle: about
5% of MP3s keep their text frames behind a large picture (MEASURED,
metascan section 5.1). No cheap check sees every retag.

#### 2.3.6 Text

- All text is UTF-8 with no NUL bytes.
- **Tag text is stored as decoded, by neither side normalised** (no NFC,
  no trimming beyond part 5's rules): two producers reading the same
  bytes MUST write the same bytes. Comparing and sorting fold later, in
  the builder.
- **Lists:** a field with several values separates them with U+001F (the
  unit separator, as mStream's `genres_concat` does). Within a list,
  byte-identical repeats are dropped, first occurrence kept.
- **Control characters:** writers replace U+0000-U+001F and U+007F inside
  a value with U+0020. A value empty after that is dropped.
- **Limits:**
  - one value: at most 255 bytes, cut at a code-point boundary, and the
    record's TRUNCATED flag set;
  - one list: at most 16 values and 1,023 bytes, **the U+001F separators
    counted**. The values are taken in order, each already cut to 255
    bytes, and the **first value that would pass either limit ends the
    list**: it and every value after it are dropped, and TRUNCATED set.
    (Five 204-byte values keep four: 4 × 204 + 3 = 819, and a fifth makes
    1,024.)
  - readers MUST accept values up to these limits, and MAY cut them
    further for display.
- **The steps run in this order:** control characters to spaces; empty
  values dropped; each value cut to 255 bytes; repeats dropped; the list
  limits.
- **A single-valued field** (title, album, the sort names, the
  MusicBrainz ids: 2.6.5) is the first value left after the empty ones
  are dropped, cut to 255 bytes; the values after it aren't the field's
  and never set TRUNCATED. (A value empty after its control characters
  became spaces isn't empty: a lone tab is stored as one space.)
- **Paths:** names are stored as the card stores them (2.8.5); the names
  the software *creates* are NFC (2.8.3).

### 2.4 The container (MSMF, MPTG, MPDJ, MPWF, MSPD)

Every binary file in this contract except the thumbnails has one frame: a
header, a section directory, then the sections, each 8-byte aligned.

#### 2.4.1 Header (the common part, 40 bytes)

| Off | Size | Field | Meaning |
|---|---|---|---|
| 0 | 4 | magic | fourcc: `MSMF`, `MPTG`, `MPDJ`, `MPWF` or `MSPD` |
| 4 | 2 | major | incompatible format version (1; MPDJ: 2) |
| 6 | 2 | minor | compatible additions (0; MPTG 1 with mood tails, 2.6.4) |
| 8 | 4 | headerBytes | the whole header (common + type-specific), a multiple of 8; the directory starts here |
| 12 | 4 | sectionCount | directory entries, ≤ 64 |
| 16 | 4 | fileBytes | the file's exact length |
| 20 | 4 | generation | the writer's generation (2.5.2) |
| 24 | 8 | cardId | the card's id (2.5.2); 0 in files written before a card has one |
| 32 | 4 | headerCrc | CRC-32 of bytes `[0, headerBytes + 32 × sectionCount)`, computed with this field set to 0 |
| 36 | 4 | reserved | 0 |
| 40 | … | type-specific fields | up to headerBytes |

#### 2.4.2 Section directory (32 bytes per entry, right after the header)

| Off | Size | Field | Meaning |
|---|---|---|---|
| 0 | 4 | type | fourcc |
| 4 | 4 | flags | bit 0 REQUIRED: a reader that doesn't know this type MUST treat the file as absent |
| 8 | 4 | offset | from the file's start; a multiple of 8 |
| 12 | 4 | bytes | the section's length |
| 16 | 4 | count | records (0 for a blob) |
| 20 | 4 | stride | bytes per record (0 for a blob); for an array, bytes = count × stride |
| 24 | 4 | crc | CRC-32 of the section's bytes |
| 28 | 4 | reserved | 0 |

Layout rules: sections are in increasing offset order and don't overlap
(a section of 0 bytes, such as an empty RECS, shares its offset with the
next one); the gaps between them are zero padding of under 8 bytes; the
last section ends exactly at fileBytes; a type appears at most once per
file.

So that two writers produce the same bytes:

- **Order.** Sections are written in the order of their format's section
  table (2.5.3, 2.6.2, 2.12.5, AUTODJ-INDEX.md 4.2, WAVEFORM-INDEX.md 3.2),
  and the directory lists them in that order. The first starts right after
  the directory (at headerBytes + 32 × sectionCount); each next one at the
  previous one's end, rounded up to 8. (MPDJ pads its header so that its
  first section starts on a slot boundary: AUTODJ-INDEX.md 3.3. So does
  MPWF, whose 224-byte header puts its one section at byte 256:
  WAVEFORM-INDEX.md 3.)
- **Presence.** A REQUIRED section is always present, even with no
  records. An optional section is present exactly when its format's
  table says so, and is never written empty.
- **The values a writer would otherwise choose** (cardId, commitId,
  runId, the times, the generation, the order of SRVS's servers) come
  from the caller; the conformance fixtures supply them (2.17).
- The device's private sections in `/.player/tags.bin` (3.3.2) follow
  the contract's sections.

#### 2.4.3 Validation

A reader MUST treat a file as **absent** when any of these fails:

- **the frame:** the magic; a supported major; headerBytes a multiple of
  8 and at least its format's v1 header (MPDJ's: v2's 104 bytes); at
  most 64 sections; headerCrc;
  fileBytes equal to the length on the card;
- **the directory:** 2.4.2's layout rules (offsets multiples of 8 in
  increasing order, the first at the directory's end, each next one under
  8 bytes past the end of the one before, the last ending at fileBytes, no
  type twice); no REQUIRED section of a type the reader doesn't know
  (2.4.5); every section its format requires present; for each known
  array (MSMF's ACKS aside: below), a stride at least its v1 stride (a
  later minor's longer rows are read by their known prefix) and bytes =
  count × stride; for each known blob, count and stride 0;
- **the header's own fields:** the counts it states equal its sections'
  (MPTG recordCount and folderCount, MPDJ rowCount and pathCount), and
  2.4.5's values that make a file absent (MPTG source, MPDJ scoreKind,
  MPWF slotBytes and barCount);
- the CRC of each section the reader uses;
- the bounds checks of the section rules below.

**The structure the device relies on** is checked too, because a writer
bug can produce valid CRCs over a wrong order, and the builder is a
streaming merge that assumes canonical order and follows `FOLD.parent`.
In the sections a reader uses, each of these MUST hold, or the file is
absent:

- **FOLD:** folder 0 is there (folderCount is at least 1), its parent is
  0xFFFFFFFF and its name offset is 0; every other folder's parent is
  lower than its own index, and is the folder just before it or one of
  that folder's ancestors (strict pre-order, checked with a stack);
  siblings' names strictly increase by bytes (2.6.8).
- **firstRecord** of each folder equals the number of records whose
  folder index is lower.
- **RECS:** folder indexes are below folderCount; records strictly
  increase by (folder index, name bytes).
- **Names** (folders and records) are non-empty, contain no `/`, and
  are not `.` or `..`.
- **Paths:** `/music/` and the path of every folder and record (and every
  LIBR root and PEND path) is at most 255 bytes of UTF-8 (2.8.2; the
  software keeps to it by 2.8.3, step 5, the device by its walk), so a
  reader's path buffers and its folder stack are bounded (at most 124
  levels).
- **Strings** (2.4.4): every offset a reader uses is inside its section
  with a NUL after it inside, and the strings a reader uses lie in
  2.4.4's order: each starts at or after the end of the one before it in
  that order (gaps are allowed: a later minor's strings fill them). So a
  reader reads each string section front to back, in one pass; the
  builder reads STRS as two runs at once (the producer and the folder
  names; then, from the first record's name on, the records' names and
  runs) and combines their two CRCs into the section's.
- **HIDX**, when used: present when recordCount > 0 (2.6.2); recordCount
  entries, strictly increasing by (pathHash, record), each record once,
  each pathHash equal to its record's path hash. A streaming reader MAY
  check the last two against the records' own (pathHash, record) pairs
  through an order-free 128-bit digest, as the player's does: with the
  strict order and the count, equal digests mean each record once with
  its own hash, all but certainly.
- **ORIG:** its count equals recordCount (2.6.6).
- **COMP:** exactly one `MPTG` entry, then at most one `MPDJ` (2.5.3);
  an entry of another kind is ignored wherever it stands (2.4.5); each
  name matches `^tags-[0-9a-f]{8}\.bin$` for MPTG or
  `^autodj-[0-9a-f]{8}\.bin$` for MPDJ, and its 8 digits are the entry's
  generation. An `MPWF` entry isn't counted in this, and a bad one costs
  only itself: a second one, or a name other than
  `^waves-[0-9a-f]{8}\.bin$` with the entry's generation, leaves the root
  valid with no waveform index (2.5.3).
- **LIBR:** each root a relative path made of names (as above), the
  roots strictly increasing by bytes.
- **ACKS**, the one optional section whose failure costs only itself
  (2.5.6): a reader that uses it checks its stride, its length, its CRC
  and its order, and one that fails makes ACKS absent, never the root.
- **MPDJ:** AUTODJ-INDEX.md section 8's checks: the header's values, the
  selection fields, the sections' order, DJPH strictly increasing with
  its rows in range, and each slot as it is used (a slot whose own CRC
  fails is one bad slot to the device, not an absent file:
  AUTODJ-INDEX.md 8.5).
- **MPWF:** WAVEFORM-INDEX.md section 8's checks: the header's values, WVSL
  at byte 256 as the one section, its stride exactly 256, and each slot as
  it is used (a slot whose own CRC fails costs one lookup, not the file; a
  good CRC over a hash out of order makes the file absent:
  WAVEFORM-INDEX.md 8.3).
- **MSPD:** entries are in 2.12.5's order, each group strictly increasing;
  an op of 0 makes the plan absent; paths are non-empty, relative and
  made of names (no empty, `.` or `..` component), so no plan can name a
  file outside `/music`. (An op above 3 doesn't make the plan absent: it
  stops the software, 2.4.5, and isn't placed in the order.)

Checks that need a whole section MAY run while the section streams; a
failure found mid-stream makes the file absent from then on (for a build
from T: 3.4.2 restarts it without T). Each check is on 2.17's hardening
list.

An absent file is never an error the listener must clear: each side falls
back as section 2.9 says. The device MAY skip a large section's CRC on
later boots once it has checked that same file (by headerCrc and
generation) and noted it in `/.player`.

#### 2.4.4 String sections (`STRS`, `OSTR`)

- A blob of NUL-terminated UTF-8 strings.
- Byte 0 is NUL, so **offset 0 is the empty string** and means "absent".
- Every referenced offset MUST be inside the section, with a NUL after it
  inside the section.
- Strings are **not shared**: each reference gets its own copy (a shared
  copy would save about 0.4 MB at 20k tracks; byte-identical output from
  two writers is worth more). An empty string is offset 0 and is never
  written.
- **The order:** the leading NUL; then the strings the header names, in
  header-field order; then the format's own:
  - MSMF: `producer`, `serverRevision`; then the COMP names in COMP
    order; then the LIBR roots in LIBR order (SRVS and ACKS have no
    strings);
  - MPTG: `producer`; then 2.6.8's order;
  - MPDJ: `modelId`, `modelVersion`, `metric`, `license`, `attribution`;
    nothing else in its minor 0 (AUTODJ-INDEX.md 4.6);
  - MPWF: none, it has no string section (WAVEFORM-INDEX.md 3.2);
  - MSPD: the PEND paths in PEND order.
- `OSTR` follows 2.6.8.
- Readers check that the strings they use come in this order (2.4.3): a
  writer that shared or reordered strings makes its file absent.

#### 2.4.5 Versions and compatibility

- **Major.** A reader supports a set of majors (v1 readers: {1}; MPDJ's
  readers: {2}, AUTODJ-INDEX.md 9.1); a file of another major is absent to
  it. The device then behaves as if the file weren't there. The software
  MUST NOT write to a card where **any** contract-named file in
  `/.mstream` (`manifest.bin`, `manifest.tmp`, `pending.bin`,
  `pending.tmp`, `tags-*.bin`, `autodj-*.bin`, `waves-*.bin`) carries a
  known magic with a major it doesn't know (for MPDJ it knows 1, the
  retired v1 draft, and 2). It checks the magic and the major alone, before
  any CRC, so a newer writer's half-finished commit stops it too; it reports
  the card read-only and asks for an update. The check comes before its
  first write of any kind, `run.lock` and the private files included, and a
  private file of 2.12.7 whose `version` it doesn't know stops it the
  same way.
- **Minor.** Readers accept any minor.
  - New fields go only at the **end** of a record (a larger stride) or of
    the header (a larger headerBytes).
  - A reader reads the prefix it knows and skips the rest; reading a
    shorter record than it knows, it treats the missing tail as zeros.
    A field may instead be whole or absent, and says so: MPTG's mood
    tail (2.6.4) is read only from RECS rows of 80 bytes or more, never
    from a shorter row filled out with zeros. Knowing a longer record
    never raises the smallest stride a reader accepts: that stays the v1
    stride (MPTG RECS: 72), so every file of an older minor still reads.
  - So **every field added in a minor version MUST use all-zero bytes to
    mean "absent or unknown"**.
  - **Every minor addition MUST be re-derivable from the card and the
    server.** An older writer that carries a file forward drops what it
    doesn't know, and the next newer run derives it again. A fact that
    can't be re-derived (a listener's answer, say) needs a new major, or
    the software's private state (`state.json`, 2.12.7).
- **New sections** are skipped by readers that don't know them, unless
  flagged REQUIRED.
- **MPWF has less room.** WVSL at byte 256, its stride 256, must end the
  file: a new section, a longer header or a longer slot makes the file
  absent, and so needs a new major. A minor has only the header's spare
  bytes (WAVEFORM-INDEX.md 8.2, 9).
- **New flag bits** are ignored by older readers. Writers set only bits
  they define. The exception is a field that reserves its bits for good:
  MPTG's moodFlags bits 3-7 and its byte 79 (2.6.4) never get a meaning
  in major 1, and a reader that finds one set refuses that record's tail
  (the record has no scores; the record and the file are fine).
- **New enum values:** where 0 has a meaning of its own, "read it as 0"
  would be wrong, so each field says what an unknown value means:

| Field | An unknown value reads as |
|---|---|
| RECS `container` (4-254) | 0, unknown (the device goes by the extension anyway) |
| RECS `camelot` (above 24) | 0, none |
| RECS `picMime` (above 3) | 3, other: not decoded |
| RECS `picCoding` (above 3) | no picture: picOffset and picLength ignored |
| RECS `flags` compilation (3) | 0, not said |
| MPTG `source` (0, or above 3) | the file is absent |
| MPDJ `scoreKind` (not 1) | the file is absent |
| MPDJ `selKind` (above 1) | read: readers use only selHead and selFloor (AUTODJ-INDEX.md 9.3) |
| MPWF `slotBytes` (not 256), `barCount` (not 240) | the file is absent |
| MSMF COMP `kind` | the entry is ignored |
| MSPD `op` (above 3) | the software MUST NOT write, as for an unknown major |
| ORIG `convertedTo` (not a container code) | a conversion of unknown kind: not VERIFIED, never adopted |
- **These need a new major:** changing a field's meaning, size or
  position; an ordering rule readers rely on; a new REQUIRED section that
  older readers can't skip safely.
- **Writers** write the newest minor they know, in the newest major both
  sides read (the device lists its majors in `/.player/device.txt`,
  2.15). MPDJ has one: v2, written only when the device lists it. So has
  MPWF: v1, likewise. MPTG's minor follows its data instead: minor 1,
  with RECS rows of 80 bytes, when a record has a mood tail (2.6.4), else
  minor 0 with rows of 72, so a card with no moods stays byte for byte
  what an older writer made. No reader consults the minor.

### 2.5 `manifest.bin` (MSMF): the commit point

A small file that says which companion files make up the card's current
state. Writing it, through `manifest.tmp`, is the moment a run's work
becomes visible. The per-file ledger lives in the `ORIG` section of the
tags file it names (2.6.6), so paths are not stored twice and the device
reads the root with one small read at every boot.

#### 2.5.1 Header (type-specific part; headerBytes = 96)

| Off | Size | Field | Meaning |
|---|---|---|---|
| 40 | 4 | commitTime | Unix seconds (UTC) by the writer's clock; informational |
| 44 | 4 | flags | bit 0 FINAL: this commit ended a run (clear: a checkpoint inside one) |
| 48 | 8 | commitId | a random u64, new for every commit |
| 56 | 16 | serverInstance | the mStream server's instance UUID, 16 bytes in RFC 4122 order (2.3.1); zeros: unknown (part 4, A6) |
| 72 | 4 | producer | STRS: the writer and its version, `mstream-terminal 0.13.0` |
| 76 | 4 | serverRevision | STRS: the sync manifest's `revision` (its ETag) when the selection was read; "" unknown |
| 80 | 4 | baseGeneration | the generation this commit replaced (0 for the first) |
| 84 | 4 | reserved | 0 |
| 88 | 8 | serverUrlKey | the FNV-1a 64 of the server's normalised base URL (below); 0 unknown |

**The server's identity** (used by 2.11):

- **serverInstance** is A6's id when the server gives one.
- **serverUrlKey** is always written in v1, so the guard works before A6
  ships. The URL is normalised first: the scheme and the host in lower
  case; no user name, password, query or fragment; an empty port, or the
  default one (80 for http, 443 for https), dropped, any other written in
  decimal without leading zeros; the path kept, every trailing slash
  removed. `HTTP://Music.Example:3000/` becomes `http://music.example:3000`,
  whose key is ED901EA3EE763AC7. Only the hash is on the card, never the
  URL or a token.
- The same server reached through two URLs (the LAN and a tunnel, say)
  has two keys. The listener's "same server" answer (2.11) is kept in the
  software's private state (`state.json`, 2.12.7), as a list of keys known
  to be this card's server (one list for each of the card's servers:
  2.5.5).
- **The root's server is server 0 of the ledger.** Each ledger row names
  the server its file came from (ORIG's `server`, 2.6.6): 0 is the one
  these header fields describe, and the card's other servers are listed
  in SRVS (2.5.5). The root's server is one the software reaches by its
  own URL, never a federation peer: a card filled from peers alone names
  their parent here.
- **These fields are server 0's alone.** A run that doesn't read server 0
  carries serverInstance, serverUrlKey and serverRevision forward from
  the root before, unchanged: written from the server it did read, they
  would make every row of server 0 that server's. Another server's
  revision (2.10.2) is the software's private state (2.12.7); a peer has
  no sync manifest.

#### 2.5.2 Generation, commit id, card id

- **generation** counts commits on this card. The first is 1; each commit
  is the previous root's generation + 1. If no valid root exists but
  generation-named files do, the next generation is one more than the
  largest found: a name is never reused. Every writer (the terminal, the
  device's future sync) counts from the same root.
- **commitId** tells two commits of the same generation apart (a restored
  backup of `/.mstream`, say).
- **cardId** is a random u64 made at the first commit and kept from then
  on. Every file the software writes carries it.
- The device keys everything it derives from T on the triple **(cardId,
  generation, commitId)**.

#### 2.5.3 Sections

| Type | Flags | Stride | Content |
|---|---|---|---|
| `COMP` | REQUIRED | 40 | the commit's companion files |
| `LIBR` | | 4 | library roots: STRS offsets of folders relative to `/music` (2.8.6), sorted by their bytes; present exactly when there is a root other than `/music` (absent: one root, `/music`) |
| `STRS` | REQUIRED | blob | strings |
| `SRVS` | | 40 | the card's servers other than the root's (2.5.5); present exactly when a row of the root's tags file names one. The device never reads it |
| `ACKS` | | 24 | the plays of the device's log the software has (2.5.6); present exactly when it has one to acknowledge |

`COMP` entry (40 bytes):

| Off | Size | Field | Meaning |
|---|---|---|---|
| 0 | 4 | kind | the companion's fourcc: `MPTG`, `MPDJ` or `MPWF` |
| 4 | 4 | generation | the companion's own header generation (older than the root's when a file was reused) |
| 8 | 4 | fileBytes | its exact length |
| 12 | 4 | headerCrc | its headerCrc |
| 16 | 4 | name | STRS: its file name inside `/.mstream/` (`tags-0000002a.bin`) |
| 20 | 4 | reserved | 0 |
| 24 | 16 | key | MPDJ: the selection signature (AUTODJ-INDEX.md 6); zeros for MPTG and MPWF |

- A root MUST list exactly one MPTG companion (source 2 or 3), at most one
  MPDJ and at most one MPWF, in that order. Each name is `tags-<gen>.bin`,
  `autodj-<gen>.bin` or `waves-<gen>.bin` with the entry's own generation
  (2.4.3).
- A companion is valid only when **all** of these hold: the file exists;
  it validates (2.4.3); its header's generation, fileBytes and headerCrc
  equal the entry's; for an MPDJ, the selection signature in its header
  equals the entry's key; for an MPWF, the entry's key is zeros.
- A companion that fails is absent. The root stays valid.
- **A bad MPWF entry costs only itself** (WAVEFORM-INDEX.md 7.2), where a
  bad MPTG or MPDJ entry makes the root absent: of two MPWF entries neither
  counts, a name that isn't `waves-<gen>.bin` with the entry's generation
  leaves the root valid with no waveform index, and readers don't check the
  entry's place in COMP. Its name is still a string of the root: an offset
  outside STRS, or out of 2.4.4's order, fails the root, as for any kind.

#### 2.5.4 Which root counts

Readers look at both `manifest.bin` and `manifest.tmp`:

1. Validate each (2.4.3).
2. If both are valid, the **higher generation** wins; on equal
   generations, `manifest.bin`.
3. If only one is valid, it wins. If neither, the card has no transfer
   data. (A candidate the card fails to read isn't invalid: it may be the
   newer, and the device takes no root from the other: 3.2.2.)

A fully written `manifest.tmp` is a finished commit even if its rename
never happened: every companion it names was complete before its first
byte was written. The device never renames or deletes these files; the
software's next run finishes the rename (2.12.1, step 1).

Two valid roots with the same commitId and headerCrc are one commit seen
twice: a rename cut between its two directory writes (2.12.1, "Cut
renames"). Readers use either. The two may share one cluster chain, so
the software deletes neither until a disk check has run.

#### 2.5.5 `SRVS`: the card's other servers

A card MAY hold files from more than one server: a second mStream server,
or a federation peer reached through a server the software signs in to.
Each ledger row says which (ORIG's `server`, 2.6.6): **0 is the root's own
server** (2.5.1), and **server i ≥ 1 is SRVS entry i − 1**.

`SRVS` entry (40 bytes):

| Off | Size | Field | Meaning |
|---|---|---|---|
| 0 | 16 | serverInstance | the server's instance UUID, 16 bytes in RFC 4122 order (2.3.1); zeros: unknown (part 4, A6) |
| 16 | 8 | serverUrlKey | the key of the base URL the software reaches it at (2.5.1); 0 for a peer |
| 24 | 8 | parentKey | a peer's: the serverUrlKey of its parent, the server whose federation peer list names it; 0 otherwise |
| 32 | 4 | peerId | a peer's: its `id` in that list (mStream's `GET /api/v1/federation/peers`); 0 otherwise |
| 36 | 4 | flags | bit 0 PEER: a federation peer, reached through its parent (the parent's proxy, or a guest token the parent grants); bits 1-31 reserved |

**Writers:**

- SRVS is present exactly when a row of the root's tags file names a
  server other than the root's; it lists only servers some row names,
  and every row's `server` is 0 or names an entry. A card filled from one
  server has no SRVS and a `server` of 0 in every row: the bytes it had
  before these fields.
- **Each server once.** No entry for the root's own server: none with
  the root's serverInstance (when known) or its serverUrlKey. No two
  entries with the same non-zero serverInstance or the same non-zero
  serverUrlKey; no two peers with the same parentKey and peerId. A server
  reached by its own URL has a non-zero serverUrlKey, no PEER, and
  parentKey and peerId 0; a peer has PEER, a non-zero parentKey and
  peerId, and serverUrlKey 0. Writers set no other flag bit (2.4.5).
- **The order is the writer's** (2.4.2). A writer keeps each server's
  index from the commit before while it can. When it must renumber (a
  server's last row went), it rewrites every row's `server` in the same
  commit: SRVS and the rows' indexes are one table, read from one root and
  the tags file it names.
- No strings (2.4.4). Never REQUIRED: the device doesn't know SRVS, and an
  unknown REQUIRED section would make the whole root absent to it (2.4.2).

**Readers:**

- **The device never reads SRVS** (an optional section it doesn't know is
  skipped: 2.4.5), nor ORIG (2.6.6). Its boot, its library and its Auto DJ
  are the same with or without them.
- **The software** checks SRVS as any section it uses (2.4.3: rows of at
  least 40 bytes, bytes = count × stride, its CRC); a root whose SRVS
  fails is absent to it, as with any damage.
- A row whose `server` names no entry (no SRVS, or fewer entries) has an
  **unknown** server (2.11).
- **An entry that breaks a writer rule** above (an entry for the root's
  server; each of two entries for one server; a PEER without parentKey
  or peerId, or with a serverUrlKey; an entry without PEER that has no
  serverUrlKey, or has a parentKey or peerId) is not damage: the root
  stays valid, and every row that names it has an **unknown** server
  (2.11), whatever its fields say. The other entries keep their own
  test. A reserved flag bit is a newer minor's (2.4.5), not a broken
  rule.

**A peer's id** is its row in the parent's peer table. mStream never
gives a removed peer's id to another peer (the table's ids are
`AUTOINCREMENT`, `src/db/schema.js`): a peer paired again gets a new id,
and the old one's rows test unknown. But a parent whose database was
made anew numbers its peers from 1 again, so an old id can name another
peer. So the software keeps, in its private state (2.12.7), the
`endpointId` that the listing gives each peer of the card (the peer's
iroh identity, a public key), and reads a peer listed under the same id
with another endpointId as not that peer: unknown (proposed). Once
mStream gives a server's instance (part 4, A6; for a peer, in an answer
a federation key may read, such as its `/api/`), the instance decides
first (2.11).

**What a row's server decides,** for that row alone: the server listing
it pairs with (2.10.2), the same-server guard (2.11), and where anything
the software reports about the file goes. A play, say, goes to the row's
server; a peer's goes to its parent, with the peer's id.

**Why v1 has it from the start.** Which server a file came from can't be
derived again from the card or from a server, so 2.4.5 rules it out of a
minor version: an older writer would carry the rows forward without it,
and the next run would read another server's files as files that left
the selection. Before any writer has shipped, it costs nothing.

#### 2.5.6 `ACKS`: the plays the software has

The device's play log (2.20) is the device's to trim, and the software
never writes `/.player`. So the root tells the device which plays the
software has: an ACKS entry says that every play slot of one device and
epoch up to a seq is settled (2.20.6), and the card's copies are needed
no more.

`ACKS` entry (24 bytes):

| Off | Size | Field | Meaning |
|---|---|---|---|
| 0 | 6 | deviceId | the device's id, as its play slots give it (2.20.4) |
| 6 | 2 | reserved | 0 |
| 8 | 8 | epoch | the epoch (2.20.4) |
| 16 | 4 | seq | every play slot of this deviceId and epoch with a seq up to this one is acknowledged |
| 20 | 4 | reserved | 0 |

**Writers:**

- Entries in order: by deviceId's bytes, then epoch as an unsigned
  integer, each (deviceId, epoch) once. Present exactly when there is an
  entry; never REQUIRED (the device before the play log doesn't know it,
  and an unknown REQUIRED section would make the root absent to it); no
  strings.
- An entry's seq is the posted mark of 2.20.6, never above the highest
  seq the software read from this card's log for that device and epoch.
- **ACKS goes only into a commit a run makes anyway**: a checkpoint or
  the final commit of a run that syncs (2.12.1, steps 9 and 12), never a
  commit made for it alone. Every new commit makes the device build its
  library again at its next boot (3.2.2), which acknowledging plays isn't
  worth. Between syncs the device trims by its cap (2.20.2).
- Each commit carries the root before's entries forward, each raised to
  the software's mark and never lowered; a run that doesn't read the log
  carries them unchanged. An entry MAY be left out once the log holds no
  play of its deviceId and epoch (the device trimmed them): it keeps
  nothing more.

**Readers:**

- **The device** reads ACKS to trim its log (2.20.2) and, at boot, to
  reserve seqs up to it (2.20.4; with listening stats also their gap,
  docs/LISTENING-STATS.md 5.6). It checks the section as 2.4.3 says
  (rows of at least 24 bytes, bytes = count × stride, its CRC, the
  order); one that fails is ignored, and the root stays valid: ACKS only
  trims and reserves, so losing it only keeps more plays.
  So a reader takes ACKS outside its container's check of the sections
  it knows (whose stride and length rules make the file absent: 2.4.3,
  the directory): it finds ACKS by its type in the directory and checks
  it on its own, so a bad ACKS never changes the root's verdict (the
  `msmf-acks-*` hardening files, 2.17). Firmware before the play log
  skips it as an optional section it doesn't know (2.4.5).
- **The software** reads it to carry it forward, by the same checks, and
  writes it again from its marks (`state.json`, 2.12.7) when it fails.

### 2.6 Tags files (MPTG v1)

One format for both producers:

- `/.mstream/tags-<gen>.bin`, source 2 (or 3, the device as the sync
  agent): the software's records and its ledger;
- `/.player/tags.bin`, source 1: the device's records. It MAY carry
  device-private sections (section 3.3.2), which other readers skip.

#### 2.6.1 Header (type-specific part; headerBytes = 72)

| Off | Size | Field | Meaning |
|---|---|---|---|
| 40 | 1 | source | 1 the device's scan, 2 the transfer software, 3 the device as the sync agent |
| 41 | 1 | reserved | 0 |
| 42 | 2 | parserVersion | the producer's own reader version (the device rescans records of an older version of its own parser); 0 unknown |
| 44 | 2 | readRules | the version of part 5's reading rules the records follow (1) |
| 46 | 2 | reserved | 0 |
| 48 | 4 | recordCount | = RECS count |
| 52 | 4 | folderCount | = FOLD count |
| 56 | 4 | albumValues | distinct album values, for pre-sizing |
| 60 | 4 | artistValues | distinct artist and album-artist values, for pre-sizing |
| 64 | 4 | producer | STRS: the writer and its version |
| 68 | 4 | reserved | 0 |

- **Every record in one file was read under the header's parserVersion
  and readRules.** A software whose reader or rules version changed reads
  every record it carries forward again from the card file (2.10.2)
  before it writes the next tags file; it never mixes versions in one
  file.
- **albumValues and artistValues** are always computed by writers: the
  number of distinct values by bytes over every record's list items
  (artistValues counts the artist and album-artist items together).
  Readers use them only to pre-size; a wrong count costs memory, never
  correctness.

#### 2.6.2 Sections

| Type | Flags | Stride | Content |
|---|---|---|---|
| `FOLD` | REQUIRED | 16 | the folder table |
| `RECS` | REQUIRED | 72 | one record per file; 80 (minor 1) when a record has a mood tail (2.6.4) |
| `STRS` | REQUIRED | blob | names and tag strings |
| `HIDX` | | 12 | the path-hash index; present exactly when recordCount > 0 |
| `ORIG` | | 80 | the ledger, one row per record (the device ignores it); present exactly when the source is 2 or 3 and recordCount > 0 |
| `OSTR` | | blob | the ledger's strings (server paths), apart so the device can skip them; present exactly when ORIG is |

#### 2.6.3 `FOLD`: folders (16 bytes)

| Off | Size | Field | Meaning |
|---|---|---|---|
| 0 | 4 | parent | folder index; 0xFFFFFFFF for folder 0 |
| 4 | 4 | name | STRS: the folder's name as the card stores it (folder 0: offset 0) |
| 8 | 4 | flags | bit 0 OWNED: the producer created this folder (sources 2 and 3); bit 1 THUMB: `/.mstream/thumbs` has this album folder's thumbnail (2.14.1) |
| 12 | 4 | firstRecord | the number of records whose folder index is lower, so its records run to the next folder's firstRecord (or recordCount), and an empty folder's equals the next one's |

**Folder 0 is `/music`**, and is always there, even in a file with no
records. The table holds every ancestor of a record, and every OWNED
folder, even an empty one, so the software can remove it later, with its
ancestors (a parent the listener made stays in the table, without
OWNED), and no other folder. A folder's path is `/music` followed by `/`
and each folder's name from the root down.

#### 2.6.4 `RECS`: records (72 bytes; 80 with the mood tail)

| Off | Size | Field | Meaning (absent value) |
|---|---|---|---|
| 0 | 4 | folder | FOLD index |
| 4 | 4 | name | STRS: the file name as the card stores it |
| 8 | 4 | strings | STRS: this record's string run (2.6.5); 0 none |
| 12 | 4 | size | the card file's size in bytes (FAT32 files are < 4 GiB) |
| 16 | 4 | fatTime | 2.3.4 (0 unknown) |
| 20 | 4 | durationMs | length in ms (0 unknown); within ±100 ms of the played length (2.17) |
| 24 | 8 | qfp | 2.3.5, of the card file (0 unknown; the software MUST fill it, the device MAY) |
| 32 | 4 | known | which fields the producer looked for (table below) |
| 36 | 2 | flags | table below |
| 38 | 2 | year | (0) |
| 40 | 2 | track | track number (0) |
| 42 | 2 | trackTotal | (0) |
| 44 | 2 | disc | disc number (0) |
| 46 | 2 | discTotal | (0) |
| 48 | 2 | bpm10 | BPM × 10 (0) |
| 50 | 2 | rgTrackGain | i16, ReplayGain track gain in hundredths of a dB (valid with HAS_RG_TRACK) |
| 52 | 2 | rgAlbumGain | i16, album gain, the same (valid with HAS_RG_ALBUM) |
| 54 | 2 | rgTrackPeak | peak × 10,000, saturating at 65,535 (0 none) |
| 56 | 2 | rgAlbumPeak | the same |
| 58 | 1 | container | 0 unknown, 1 MP3, 2 FLAC, 3 Opus, 4-254 reserved, 255 not audio (an owned image or other file) |
| 59 | 1 | camelot | 0 none; 1-12 = 1A-12A (minor); 13-24 = 1B-12B (major) |
| 60 | 4 | picOffset | file offset of the elected embedded picture's anchor, per picCoding (below; 0 none) |
| 64 | 4 | picLength | its stored length, per picCoding (below) |
| 68 | 1 | picType | ID3/FLAC picture type (3 = front cover); meaningful only with picOffset |
| 69 | 1 | picMime | 0 none, 1 JPEG, 2 PNG, 3 other |
| 70 | 1 | picCoding | 0 raw, 1 ID3 unsynchronised, 2 base64 FLAC PICTURE across Ogg pages, 3 APEv2 binary item |
| 71 | 1 | reserved | 0 |

**The path** of a record, relative to `/music`, is its folder chain's
names and its own name joined with `/`. Its path hash (2.3.3) is over
`/music/` + that path.

**`flags` (u16):**

| Bits | Meaning |
|---|---|
| 0-1 | compilation: 0 not said, 1 yes, 2 said no |
| 2 | HAS_RG_TRACK |
| 3 | HAS_RG_ALBUM |
| 4 | RG_FROM_R128: an Opus R128 gain q (a Q7.8 integer), converted: `rg = (q / 256 + 5) × 100`, computed in integers as `(q + 1280) × 25 / 64` rounded half away from zero (the reference moves from −23 LUFS to −18 LUFS; 5.3) |
| 5 | NO_TAGS: the file was read and carries no tags |
| 6 | UNREADABLE: the producer couldn't parse it; every tag field is absent |
| 7 | TRUNCATED: a value or a list was cut (2.3.6) |
| 8 | BPM_ANALYSED: bpm10 and camelot are mStream's analysis, not the file's tags |
| 9 | FROM_API: the tag fields are mStream's API values, not a reading of the card file (2.7) |
| 10-15 | reserved |

**The picture's anchor** (picOffset, picLength), per picCoding:

| picCoding | picOffset | picLength | The reader |
|---|---|---|---|
| 0 raw (ID3v2 APIC, FLAC PICTURE) | the image data's first byte, after the frame's or block's own header | the image data's bytes | reads them as they are |
| 1 ID3 unsynchronised (v2.3 tag-level, v2.4 tag- or frame-level) | the image data's first stored byte | the stored bytes, before re-synchronising | undoes the unsynchronisation as it reads |
| 2 base64 across Ogg pages (Opus `METADATA_BLOCK_PICTURE`) | the value's first base64 character, after the `=` | the number of base64 characters; the Ogg page headers in between are not counted | skips each page header it meets, decodes, and takes the image data from the decoded FLAC PICTURE block |
| 3 APEv2 binary item | the first byte after the description's NUL | the item's remaining bytes | reads them as they are |

A compressed or encrypted ID3v2 frame (the v2.3 and v2.4 frame flags) is
never elected: the election (5.3) passes over it to the next picture.

**`known` (u32)**, one bit per field the producer looked for. A known
field that is zero or empty is *absent from the file*; an unknown one is
*not reported*. The builder treats both the same way (2.9); the bits are
for diagnostics, for the parity test, and for Stage B. So that two
readers of one file agree, `known` doesn't depend on which tags a file
happens to carry:

- a readable audio file, NO_TAGS included: every bit the record's
  readRules define (readRules 1: bits 0-16), whatever its container;
- an UNREADABLE file: 0 (and durationMs 0);
- a FROM_API record: the bits of the fields it filled (2.7);
- a non-audio record (container 255): 0.

A later readRules that reads a new field adds its bit; a record without
it tells the builder that field was never looked for.

| Bit | Field(s) | Bit | Field(s) |
|---|---|---|---|
| 0 | title | 9 | track, trackTotal |
| 1 | artist | 10 | disc, discTotal |
| 2 | album | 11 | durationMs |
| 3 | albumArtist | 12 | bpm10 |
| 4 | genre | 13 | camelot |
| 5 | composer | 14 | ReplayGain (gains and peaks) |
| 6 | the four sort fields | 15 | compilation |
| 7 | the two MusicBrainz ids | 16 | picture |
| 8 | year | 17-31 | reserved |

**Records for non-audio files** (container 255) have strings = 0, known =
0 and qfp filled. They exist so the software can own a file it wrote,
such as a `cover.jpg` (part 7, U9). The device takes nothing from them
but their ownership (2.14.3).

**The mood tail (minor 1).** With a RECS stride of 80 or more, bytes
72-79 of every record hold that track's mood scores: mStream's eight mood
heads, from its `POST /api/v1/db/mood-scores` (the mood filters,
docs/MOOD-FILTERS.md 5.1-5.3). A stride under 80 means no record has
one. 72 stays the smallest stride a reader accepts (2.4.3, 2.4.5): raising
it would make every card written before the tail absent. Only sources 2
and 3 write a tail; the device's own `/.player/tags.bin` stays at 72.

| Off | Size | Field | Meaning |
|---|---|---|---|
| 72 | 1 | moodFlags | bit 0 PRESENT; bit 1 sad beat happy; bit 2 aggressive beat relaxed; bits 3-7 are 0 |
| 73 | 1 | valence | the larger of happy and sad, 0-100; 255 if either is NULL |
| 74 | 1 | energy | the larger of relaxed and aggressive, the same |
| 75 | 1 | instrumental | 0-100; 255 NULL |
| 76 | 1 | acoustic | 0-100; 255 NULL |
| 77 | 1 | party | 0-100; 255 NULL |
| 78 | 1 | danceable | 0-100; 255 NULL |
| 79 | 1 | reserved | 0 |

- **A value** is `min(100, max(0, floor(score × 100 + 1e-9)))`, computed
  in f64 from the score mStream stores, so a score outside 0-1 clamps. A
  plain floor is wrong at 0.29, 0.57 and 0.58 (0.29 × 100 is
  28.999999999999996); the slack form is exact on the server's grid of 4
  places (it stores `Math.round(mean × 1e4) / 1e4`), so a correctly
  rounded JSON parse can't move a byte.
- **The order bits** come from the raw doubles: bit 1 when sad > happy,
  bit 2 when aggressive > relaxed, so a tie is happy's or relaxed's. A
  writer writes 0 when either head is NULL; a reader ignores an order bit
  whose value byte is 255.
- **No server row** (a track the server hasn't analysed, an owned file
  with no server track, a peer's track): 8 zero bytes. A row whose heads
  are all NULL is `01 FF FF FF FF FF FF 00`: analysed, unlike no row, so
  it still counts in an album's denominator.
- **Valid.** A reader takes a tail only if bit 0 is set, bits 3-7 are 0,
  byte 79 is 0, and each of bytes 73-78 is 0-100 or 255. Otherwise that
  record has no scores, and the record and the file are fine: no check
  of 2.4.3 looks at the tail. So `mptg-minor-1`'s 0xAB bytes (flag bits
  0xA8) read as no scores.
- **Reserved:** bits 3-7 and byte 79 never get a meaning in major 1
  (2.4.5). A later field goes from byte 80.
- **Writing:** rows of 80 bytes and minor 1 when a record has a tail, else
  rows of 72 and minor 0 (2.4.5), so a card with no moods stays byte for
  byte. The reader goes by the stride alone, never by the minor.

MOOD-FILTERS.md 5.7 works one track through: the scores `[0.7012, 0.3104,
0.5803, 0.7, 0.2999, null, 0.4999, 0.29]`, in mStream's `MOOD_COLUMNS`
order (danceable, happy, sad, relaxed, aggressive, party, acoustic,
instrumental), are the tail `03 3A 46 1D 31 FF 46 00`. The device makes a
track's mood word of the tail (3.4.3).

#### 2.6.5 The string run

At `strings`, inside STRS: one byte **n** (the number of fields, 0-255),
then n NUL-terminated strings in this order. A field at an index ≥ n is
absent. Offset 0 is an empty run (no tags).

| # | Field | Holds (part 5 has the reading rule) |
|---|---|---|
| 0 | title | the first value |
| 1 | artist | every artist value, a list (`A feat. B` stays one value) |
| 2 | album | the first value |
| 3 | albumArtist | every album-artist value, a list |
| 4 | genre | every genre item, a list, ID3 numeric genres resolved to names |
| 5 | composer | every composer value, a list |
| 6 | titleSort | the first value |
| 7 | artistSort | the first value |
| 8 | albumSort | the first value |
| 9 | albumArtistSort | the first value |
| 10 | mbAlbumId | the MusicBrainz release id, trimmed |
| 11 | mbRecordingId | the MusicBrainz recording id, trimmed |

- **n** is the index of the last non-empty field plus one; a record with
  no field has strings = 0. So the same values always give the same run.
- A minor version adds fields only at the end of the run; an older reader
  stops at the fields it knows.
- Derived values (mStream's primary artist, the display join, the genre
  split) are **not** stored: they are the builder's (section 5.4).

#### 2.6.6 `ORIG` and `OSTR`: the ledger (80 bytes per row)

Row i describes the same file as record i; the count MUST equal
recordCount, or the section is invalid. The device ignores both
sections. To the software, a source 2 or 3 tags file without a valid ORIG
is a card with no ledger (2.11); the device still uses its records.

| Off | Size | Field | Meaning (absent value) |
|---|---|---|---|
| 0 | 4 | serverPath | OSTR: mStream's `filepath` (`vpath/relative/path.ext`) as the server returned it ("" for an owned file with no server track) |
| 4 | 4 | mstreamId | mStream's track `id` (0; ids ≥ 2^32 are stored as 0) |
| 8 | 4 | albumId | mStream's `album-id` (0) |
| 12 | 4 | artistId | mStream's `artist-id` (0) |
| 16 | 16 | audioHash | mStream's `audio-hash` as 16 bytes (zeros) |
| 32 | 16 | fileHash | mStream's `hash` as 16 bytes (zeros) |
| 48 | 8 | serverModified | mStream's `modified`, epoch ms (0) |
| 56 | 8 | serverSize | mStream's `file-size` of the source (0) |
| 64 | 4 | createdAt | mStream's `created-at` (SQLite `YYYY-MM-DD HH:MM:SS`, UTC) as Unix seconds (0) |
| 68 | 2 | hashV | mStream's `hash-v` (0) |
| 70 | 1 | originFlags | bit 0 HASH_SAMPLED: the server's hashes are sampled digests, exactly when `hash-v` is 2 or more and `file-size` is 26,214,400 bytes (25 MiB) or more (mStream's rust-parser, `file_size >= sample_threshold`); bit 1 VERIFIED: the download's MD5 matched `hash`; bit 2 ADOPTED: the file was on the card before and was taken into the ledger |
| 71 | 1 | convertedTo | 0: the card file is the server's bytes; else the container code (2.6.4) of a conversion |
| 72 | 2 | convertKbps | the conversion's bitrate in kbit/s (0) |
| 74 | 2 | server | the server the file came from (2.5.5): 0 the root's own (2.5.1), i ≥ 1 SRVS entry i − 1; for a row with no server track (an owned `cover.jpg`), the server of the files it was made for |
| 76 | 4 | reserved | 0 |

mStream's canonical key is `audio-hash`, else `hash`
(`COALESCE(audio_hash, file_hash)`): the key of AutoDJ rows, stars and
play counts.

**Each row is its server's.** A row's serverPath, ids and hashes are its
own server's (a peer's own, not its parent's), so two servers' rows may
share a serverPath or an id. The software pairs, guards and reports each
row with its own server (2.5.5, 2.10.2, 2.11). On a card filled from one
server every row's `server` is 0.

#### 2.6.7 `HIDX`: the path-hash index (12 bytes)

`pathHash` u64, then `record` u32, sorted by (pathHash as an unsigned
integer, record). Writers MUST include it when the file has records
(2.6.2); readers MAY build their own instead. A hit is a candidate only:
the reader MUST compare the record's full path before using it.

#### 2.6.8 Order (deterministic output)

Writers MUST order:

- **FOLD** in pre-order from folder 0, siblings by their names' bytes
  (`memcmp`, shorter first on a common prefix);
- **RECS** by folder index, then by name bytes;
- **HIDX** by (hash as an unsigned integer, record);
- **STRS**: the leading NUL, the header's `producer`, the folder names in
  folder order (folder 0's is offset 0, not written), then for each
  record in record order its name, then its run;
- **OSTR**: the leading NUL, then each row's serverPath in row order.

So the canonical order of two files compares their folders' pre-order
positions first (an ancestor before its descendants, siblings by name
bytes), then their names. It is the order of a walk that, in each folder,
lists its files by name and then descends into its subfolders by name.
The same files and values give the same bytes from both producers, and
the conformance tests compare whole files (2.17). Note that this is not
the byte order of the whole path strings: `A` and its subfolders come
before `A B`, so `A/x.mp3` comes before `A B/y.mp3` although the path
strings sort the other way (`41 2F` against `41 20`). A file in
path-string order fails 2.4.3's checks and is absent.

### 2.7 Filling a record: the card file first, mStream's API for the rest

**The rule (PROPOSED):** the software fills a record's tag fields by
reading the file it wrote, as it is on the card, by part 5's reading
rules: lofty 0.25 (MIT/Apache) with mStream's rust-parser selection rules
ported. The record is then by definition what mStream's default scanner
reads from that file, and the device's scanner, following the same
rules, reads the same. "A transfer record and a device record of one
file are equal" becomes a host test (2.17), not a hope. A converted file
is read after conversion, so its record describes the bytes on the card.

**Why not the sync manifest's metadata** (READ, mStream 926b97b1):

- Its `artist` is the display name of the track's primary artist row, and
  that name is the most common spelling across the server's whole library
  (`src/db/artist-aggregate.js`), not this file's tag.
- Its `album` is the album row's name: for albums keyed by a MusicBrainz
  id, the most common `tag_album` among their tracks
  (`src/db/album-aggregate.js`).
- In the manifest, `artists` is always `[artist]`: `manifestPage` doesn't
  run the credits enrichment (`src/api/sync.js`).
- It has no album artist, compilation flag, sort names, MusicBrainz
  release id or album gain.
- `replaygain-track` is written `|| null`, so 0.00 dB arrives as null
  (`src/api/db.js`, `renderMetadataObj`).

A device scan of the same file could never reproduce those values, and
the two modes would disagree.

**What the API supplies** (the server alone knows it):

| Record field | From | Conversion |
|---|---|---|
| bpm10, camelot | the manifest's `bpm`, `musical-key`, only when the card file's tags have none | `bpm10 = round(bpm × 10)`; the key through the Camelot rule (5.3); flags BPM_ANALYSED |
| container | the card file's bytes (an Ogg stream whose first packet is `OpusHead` is Opus, whatever `format` says) | MP3 1, FLAC 2, Opus 3 |
| the ledger (ORIG) | the manifest entry | 2.6.6; hex digests → 16 bytes |
| size, fatTime, qfp | the card, read back | 2.3.4, 2.3.5 |
| FOLD THUMB, the thumbnail | the folder's image, else `album-art` | 2.14 |

**The fallback (FROM_API).** A software with no reader yet, or a file its
reader can't parse, MAY fill the tag fields from the API instead, and MUST
then set FROM_API and only the `known` bits of the fields it filled. A
file its reader can't parse and that it doesn't fill this way gets an
UNREADABLE record without FROM_API: that record settles ownership and
identity only, and the device reads the file itself (2.9, rule 1), since
its parser may succeed where the software's failed.

The fallback's fields:

| Record field | From | Conversion |
|---|---|---|
| title | `metadata.title` | as is |
| artist | `metadata['artist-display']` | one value: mStream has joined a multi-valued tag with ", " |
| album | `metadata.album` | as is (a server-wide spelling, see above) |
| genre | `metadata.genres[]` | joined with U+001F, at most 16 |
| year, track, disc | `year`, `track`, `disk` | null → 0 |
| trackTotal, discTotal, composer, mbRecordingId | the full set (`/api/v1/db/metadata/batch`): `track-total`, `disc-total`, `composer`, `musicbrainz-recording-id` | |
| durationMs | `duration` (seconds, real) | round(× 1000) |
| rgTrackGain | `replaygain-track` (dB) | round(× 100), HAS_RG_TRACK; null → absent |
| albumArtist, compilation, sort fields, mbAlbumId, album gain, peaks, picture | not in the API | not known |

The device uses a FROM_API record like any other (one record, whole). The
flag exists so the parity test skips it and the console can say where a
name came from.

### 2.8 Paths

#### 2.8.1 The music root

- The library is `/music` at the volume root. FAT finds it whatever its
  stored case; path hashes always use the literal lowercase `/music`.
- The software creates it if missing, and never deletes it.

#### 2.8.2 What the device can see (firmware 0.7.0; `device.txt` may widen it)

- Audio files are `.mp3`, `.flac` and `.opus`, by extension, in any case
  (`LibraryIndex::addFile`). An `.ogg` or `.oga` file is never listed,
  whatever its codec; `device.txt`'s `extensions` key says which
  extensions a firmware lists (2.15).
- Cover images are `.jpg` and `.jpeg` (`LibraryIndex::imageRank`).
- A name starting with `.` is skipped, file or folder.
- The path from the volume root (`/music/…`) is at most **255 bytes of
  UTF-8**; longer ones are skipped.
- At most **8 folder levels** below `/music` (`Library.cpp`, `kMaxDepth`).
- Each name is at most 255 UTF-16 code units, FAT's own limit.

#### 2.8.3 From a server path to a card path (the software)

The result is recorded, so the ledger, not this algorithm, is
authoritative for existing files. The algorithm is RECOMMENDED so the
terminal and a future device sync name new files alike.
`tools/cardnames.py` is its reference, and `vectors.json`'s `names`
group its vectors (2.18).

1. **Split** mStream's `filepath` at `/` into [vpath, c1, …, cn]. By
   default the vpath is dropped and the card path is `c1/…/cn`; under the
   vpath layout (2.8.6) it is kept as the first folder.
2. **Each component:**
   1. convert to NFC;
   2. replace each of U+0000-U+001F, U+007F and `" * / : < > ? \ |`
      with `_`;
   3. strip leading spaces, and trailing spaces and dots (FAT and Windows
      drop trailing ones silently);
   4. replace leading dots with `_`, or the device would hide the name;
   5. if the result is empty, use `_`;
   6. for the Windows device names `CON PRN AUX NUL COM1-COM9 LPT1-LPT9`
      (any case, with or without an extension), append `_` to the stem.
3. **The extension** stays as the server has it when it is one of
   `device.txt`'s `extensions` (2.15), in any case. A converted file
   takes its new one (`.opus`, `.mp3`). An Opus stream the server stores
   as `.ogg` or `.oga` (mStream's `format` is the extension, so it says
   `ogg` or `oga`) is copied byte for byte and named `.opus`: no
   transcode, `convertedTo` 0. Any other extension MUST NOT reach the
   card for an audio file.
4. **Depth.** Past 8 folder levels, join the 8th and deeper folders into
   one, with ` - ` between them.
5. **Length.** While `/music/` + the path exceeds 255 bytes, or a name
   exceeds 255 UTF-16 units, cut one of the names this file adds (a
   folder the card has keeps its name: step 6) and mark it:
   1. **Which.** The longest, by the bytes that can be cut: a folder's
      whole name, the file's stem (its extension and a ` (n)` of step 6
      are never cut), and for a name cut already the bytes it kept
      before its mark. Ties: the deepest. A name cut to its mark alone
      is passed over; with none left to cut, the file is skipped and
      reported.
   2. **How much.** A folder whose path ends past byte 191 (`/music/`
      counted: 64 bytes short of 255) is cut to end there. It is the
      folder of all its files, so this leaves each of them room below
      it, and it is cut alike whichever of its files is named first, in
      this run or a later one. Any other name (the file, or a folder
      ending at byte 191 or before) is cut by as much as the path is
      over. The new name, mark included, is that much shorter, or a
      byte or three more where the cut steps back to a code-point
      boundary.
   3. **The mark.** Append `~` and 4 uppercase hex digits: the low 16
      bits of the FNV-1a 64 of the name's bytes as steps 2-4 left it,
      before any cut: a folder's whole name (step 4's joined one
      included), the file's stem without its extension (`Title` for
      `Title.mp3`). A name cut twice keeps its one mark.

   Under the vpath layout (2.8.6) a library's root folder is its vpath
   as a name of step 2, cut as a folder is when it ends past byte 191,
   whatever lies below it: every run names it alike.
6. **Collisions.** Within a folder, compare names by their **match key**:
   the NFC form, then each code point's Unicode simple upper case. That
   is FAT's case-insensitive rule, and a little wider (FAT itself keeps
   an NFC and an NFD spelling apart; the key merges them, so no
   look-alike twin is ever made). An existing folder's on-card spelling
   wins, so the folders merge: a new folder, cut or not, goes into the
   folder of its key (the one spelled alike, else the first by bytes).
   The files are named in order of (server index, mStream id), so of two
   files that collide, the one with the lower mStream id keeps the name
   (of two servers' files, the lower server index first: 2.6.6, since
   ids are each server's own); the others take ` (2)`, ` (3)`… before the
   extension. A folder and a file never share a key: a new folder named
   like a file takes ` (2)`… after its name, a new file named like a
   folder before its extension. Under the vpath layout the libraries
   take their roots in order of (server index, vpath bytes): the card's
   folder of the root's key that no other library has (the one spelled
   alike, else the first by bytes), else a new folder, ` (2)`… after its
   name when the key is taken. An "already exists" from the OS is also a
   collision.
7. **Read back** the names after writing, brought back to the stored
   form by 2.8.5's per-OS rule, and record those.

About 0.6% of the paths in a measured real library need these rules:
illegal characters, a trailing dot or space, case collisions (MEASURED,
metascan section 5.7).

#### 2.8.4 Limits to respect

- A FAT32 file is at most 4 GiB − 1 bytes. The software MUST skip (and
  report) a larger one, or convert it.
- A FAT32 folder holds at most 65,536 directory entries; a file uses
  1 + ⌈UTF-16 length / 13⌉ of them.
- The device searches folders linearly, so the software SHOULD keep
  folders under about 2,000 entries.

#### 2.8.5 Names as stored

The card is the reference. **A name's canonical spelling is what FatFs
returns on the device:** the stored UTF-16 long name converted to UTF-8
(UTF-8 API, long names, code page 850 for short names). Every path hash
and every name in a record is that spelling. Not every PC lists it
unchanged, so the software brings its listing back to it:

- **Windows** lists the stored long name unchanged. Nothing to do.
- **macOS** stores names on FAT precomposed (NFC) but returns them
  decomposed (NFD) from `readdir()`, as it does for HFS+ (the reason for
  Git's `core.precomposeUnicode`). The software MUST convert every
  listed name to NFC. That is exact for every name the software creates
  (NFC, 2.8.3) and every name macOS or Windows wrote. A name some other
  system stored in NFD reads wrong on a Mac: the device then doesn't
  find T's record for it and scans the file itself (slower, never wrong),
  and the match key (2.10.2) still pairs it with its ledger row.
- **Linux:** a vfat mount without the `utf8` option or `iocharset=utf8`
  lists `?` or `:xxxx` escapes for names outside its character set. The
  software MUST read the mount's options (`/proc/self/mountinfo`) and
  refuse such a mount, saying how to remount it.
- **Others:** the software MUST refuse to write unless a C1-style check
  (6.3) has shown that the platform lists stored names unchanged.

Names that exist only as 8.3 short names with bytes above 0x7F may read
differently on the device's code page and a PC's; only hand-made files
have such names, and the device scans those itself.

#### 2.8.6 vpaths and library roots

The device names a folder album by its depth below a root: the first
folder is the artist, the second the album.

- **The default layout** drops the vpath: the card mirrors each library's
  own tree, and `/music` is the only root. Folders of two libraries with
  the same name merge.
- **The vpath layout** keeps a `/music/<vpath>/` folder per library. The
  software then MUST list each `<vpath>` in the root's `LIBR` section.
- **On the device,** a file's root is the longest LIBR folder that
  contains it, else `/music`. That applies to the listener's own files
  too.

Which layout is part 7's U2.

### 2.9 Precedence and merge (the device's builder)

One builder makes `library.idx`. Its inputs:

- **W**, the walk's listing: path, size and fatTime of every file;
- **T**, the valid MPTG companion of the valid root (2.5), if any;
- **D**, `/.player/tags.bin`, if valid;
- the file names.

For each audio file the walk found, take **one** record, whole:

1. **T's record** for that path, if its size equals the file's and its
   fatTime matches (equal, or equal after T's skew, 2.3.4), or its qfp
   was confirmed against the file (the device computes qfp only for a
   size match whose time doesn't match, and saves the confirmation, so
   it is paid once per file). Source: transfer. **Except** a T record
   flagged UNREADABLE without FROM_API: it settles only that the file is
   the software's and unchanged; for its names the builder goes on to
   rule 2, and the scan may read the file (3.3.1).
2. Otherwise **D's record** for that path, if it is a full record (the
   device's status rows for files T covers don't count, 3.3.2), its size
   and fatTime are equal, and D's parserVersion is one the builder still
   accepts (records of an older parser are rescanned). Source: device.
3. Otherwise **no record:** the file is named from its path, as today, and
   goes on the scan's list.

**Field by field,** a field absent or not known in the chosen record falls
back to the **path parse** only (today's `trackname` reading): the title
from the file name, the number and disc from the file name, the album from
the folder, the artist from the artist folder. It never falls back to the
other producer's record. A file with no record indexes exactly as today.

**Further rules:**

- **Before the first walk after a new commit,** the builder MAY take T's
  listing as W: the software listed the card moments ago. D's Software
  rows (3.3.2) whose paths the new T no longer lists are then dropped:
  the commit deleted those files, or gave them up to the listener, and
  the walk re-adds any still on the card. The device's background walk
  then confirms, and a mismatch makes the file's record fall to rule 2
  or 3 at the next build (section 3.2).
- Records for paths the walk didn't find are ignored. The device MAY drop
  them from D at its next rewrite; it never touches T.
- The device's scan never reads a file rule 1 covers (an UNREADABLE T
  record aside): transfer records save the scan.
- Paths match by their exact bytes on the device. A folder the listener
  renamed by case alone (`ACME` to `Acme`) misses T until the software's
  next run takes the new spelling (2.10.2); its files are scanned
  meanwhile.
- **Rescan tags** on the device rewrites D's records only; rule 1 still
  prefers a matching T record (part 7, U8: decided so).
- Covers have their own order (2.14.3).
- **Mood scores** come with rule 1 only: a track's mood word (3.4.3) is
  made of T's record's tail (2.6.4) when T's record is the one chosen.
  D's records carry none, so a file named by rule 2 or 3 has no scores,
  as does a T record UNREADABLE without FROM_API, whose names come from
  rule 2.
- What the builder makes of the chosen fields (the votes, the display
  join, the orders) is part 5.

### 2.10 Change detection

#### 2.10.1 The device

1. **Boot.** Read the root (2.5.4: two small reads). Compare (cardId,
   generation, commitId, T's headerCrc), the builder's rules version and
   the index's version with what `library.idx` recorded at its last build.
   Equal: load the index. Different: build from the records (section
   3.2).
2. **The walk** reads names, sizes and FAT fields from the directory
   itself (`f_readdir`). A per-folder digest over its sorted (name, size,
   fatTime) entries lets an unchanged folder be skipped. A folder's own
   FAT time isn't used: FAT doesn't update it when its contents change.
3. **Per file,** section 2.9's matches. The device computes qfp only to
   confirm a doubtful match, or on a listener's Verify.

#### 2.10.2 The software

1. **The server.**
   - **Per server** (2.5.5). Everything in this step is done for each of
     the card's servers apart: a row pairs only with its own server's
     entries (2.6.6's `server`). A run reads the servers it reaches and
     has a selection for. The rows of every other server are carried
     forward with their server side unchanged: never planned as "left
     the selection", and a file of theirs found missing is written again
     only by a run that reads its server. Their card side is still
     matched (step 2), so their stamps come from this run's listing
     (2.3.4).
   - **A 304 means "probably unchanged".** The manifest's `revision` (its
     ETag, sent back as If-None-Match on the first page; server 0's is the
     root's serverRevision, another server's the software's private
     state: 2.5.1) is the visible tracks' count, highest id, newest
     `modified` and number with art (`manifestRevision`,
     `src/api/sync.js`). mStream's scanner updates a
     changed file's row in place and keeps its id (an UPSERT), so a file
     replaced by one whose mtime isn't the library's newest (a remaster
     copied with its old mtimes kept) leaves `revision` unchanged. So the
     software reads the whole manifest without If-None-Match at least
     every 7 days or every 10th run (proposed), and in the deep check;
     part 4's A10 would close the gap.
   - **Pairing.** A ledger row pairs with the manifest entry of the same
     serverPath. A row whose serverPath is gone pairs with the one
     unpaired entry of the same audioHash (else fileHash): a move on the
     server, which the software MAY carry out as a rename on the card
     instead of a delete and a download. Several candidates: no pair. A
     row never pairs by `mstreamId` alone: ids change when the server's
     database is rebuilt; the row's ids are refreshed from its entry.
   - A paired row is unchanged when audioHash, serverSize and
     serverModified are, and fileHash too when present. `revision` counts
     the tracks with art, so an art backfill alone gives a new revision:
     then only the thumbnails are redone.
   - While the manifest says `scanning: true`, a missing path MUST NOT be
     read as a deletion.
2. **The card.**
   - **List `/music`** and match each ledger row to the listing **one
     path component at a time**, from `/music` down: a component matches
     the listed entry with the same bytes, else the one listed entry with
     the same match key (2.8.3, step 6: FAT's case-insensitive rule).
     Several entries with that key: no match.
   - **A match under another spelling** (the listener renamed `ACME` to
     `Acme` on a PC) is followed: the ledger, T's names, the path hashes,
     HIDX, DJPH and the thumbnail's name take the listed spelling. FAT
     would resolve the old spelling to the same file, so a byte-exact
     comparison would read every file as missing and the collision rule
     would then write `01 (2).mp3` beside each one.
   - Then compare each matched file's (size, fatTime), applying the skew
     rule (2.3.4) to the previous ledger:
     - equal: unchanged;
     - size equal, time different, no skew: compare qfp. Equal: unchanged
       (record the new fatTime);
     - otherwise: changed by the listener.
   - **Unmatched: missing.** Before planning "write again", the software
     looks among the files no ledger row matched for exactly one with the
     row's size and then its qfp: a move by the listener (a folder renamed
     `Album` to `Album (2019)`, say). Found: it follows the move, the row
     taking the new path (proposed; part 7, U4), rather than copying the
     album a second time. Not found: deleted by the listener.
3. **Carried records.** A record carried from the previous tags file is
   read again from the card file when the software's reader version or
   readRules changed (2.6.1).
4. **The plan:**

| Server | Card | Action |
|---|---|---|
| new in the selection | path free | write |
| changed | unchanged | replace |
| unchanged | unchanged | nothing (re-list its stamp) |
| any | changed by the listener | keep the listener's file, drop it from the ledger, report it (part 7, U5) |
| in the selection | moved by the listener | follow it (part 7, U4) |
| in the selection | missing | write again (part 7, U4) |
| left the selection | unchanged | delete |
| left the selection | changed by the listener | keep, drop from the ledger, report |

5. **A mass-deletion guard.** When the plan would delete more than half of
   the ledger's files, or most of one server's rows' audio hashes are
   missing from that server's whole manifest (another server, a rebuilt
   or emptied library), the software asks before deleting anything
   (part 7, U7).

An optional **deep check** compares qfp for every owned file: two reads
each, about 1-2 minutes for 20,000 files through a USB reader
(ESTIMATED).

### 2.11 Who may write and delete what

| Path | The software | The device | The listener |
|---|---|---|---|
| `/music/**` files in the committed ledger whose (size, fatTime) still match it (paths matched as 2.10.2 says) | create, replace, delete | read | anything |
| `/music/**` write targets of the current plan (`pending.bin`, or a valid `pending.tmp` when it is missing: 2.12.5) that the ledger doesn't list: the half-finished work of a cut run | replace, delete | read | anything |
| `/music/**` all other files | read and list only (qfp allowed) | read | anything |
| `/music/**` folders | create; remove only OWNED folders that are empty (OWNED in the ledger, or a folder op of the current plan: 2.12.5) | none | anything |
| `/music` itself | create if missing | read | anything |
| `/.mstream/**` | everything | **read only** (except as the sync agent: 2.12.4) | may delete it all (the device then scans; the software then sees a card with no ledger) |
| `/.player/**` | **read only**; it relies on `device.txt` and the play log (`plays*.jnl`, 2.20) alone, and never reads the listening stats' files (`stats.bin`, `stats-<gen>.bin`: 2.12.6) | everything | may delete it all (the device rebuilds its caches; the log's plays not yet read are lost, and so is the listening stats' history, which the device can't rebuild: the plays its trims removed are counted nowhere else on the card, mStream keeping its own record of them; and so are the playlists made on the player, `playlists/` (2.12.6), which are primary data as `stats.bin` is: made on the device, kept nowhere else; since the playlists' step 2c, 2026-12-09, a `<8 hex>.del` there is one deleted on the player, kept for its Undo until a listing of the folder purges it) |
| anything else on the card | never | never | anything |

- **A file the listener changed** stops being the software's at the next
  run (2.10.2). The software MUST NOT replace or delete it without the
  listener's explicit say-so.
- **Which server filled each file** (2.5.1, 2.5.5). A ledger row's
  server is the root's (`server` 0) or an SRVS entry. The software tests
  it against what it reads now:
  - **a server reached by its own URL** (the root's, or an entry
    without PEER) is the **same** when both serverInstance values are
    known and equal, or, failing that, by the **key rule**: its
    serverUrlKey is this URL's key, or a key the listener has already
    called the same server as this URL (the private list of 2.5.1);
  - **a peer** (PEER) is the **same** when both serverInstance values
    are known and equal, or, failing that, when the software reads it
    as peer peerId of its parent. The parent is the card's server whose
    serverUrlKey is parentKey (the root's, or an entry without PEER),
    tested by the rule above: known by its instance, it passes at a new
    URL, and with another instance it fails, whatever the key. When the
    card has no such server, the parent is tested by the key rule alone,
    with parentKey as its key;
  - either is **different** when both serverInstance values are known
    and differ, and **unknown** otherwise. Reading a server never makes
    its peers' rows the same, nor reading a peer its parent's. A row
    whose `server` names no entry, or an entry that breaks a writer
    rule (2.5.5), is unknown.

  Different or unknown: the software MUST NOT delete or replace that
  row's file without asking (part 7, U7). The guard of 2.10.2, step 5,
  applies to each server's rows as well. On a card filled from one
  server this is the test of the root's server alone, as before.
- **A card with music and no ledger:** every file on it is the
  listener's. The software MAY take files that equal what it would write
  into the ledger (ADOPTED), only with the listener's consent (part 7,
  U6).
- **The device never writes or deletes anything under `/music`.** A
  future "delete from the card" on the device would be a listener's
  action; its effect on the ledger is part 7's U4.

### 2.12 Atomicity and crash safety

**The principle:** no contract file is modified in place. Each is written
aside and renamed into place, or written under a new generation-numbered
name that nothing references until a root names it. Every reader
validates sizes and CRCs, and an invalid file is absent. So a card pulled
at any moment leaves the last committed state, plus files the identity
rules handle.

#### 2.12.1 A transfer run

1. **Settle the root.** Pick it (2.5.4). If `manifest.tmp` and
   `manifest.bin` are one commit seen twice (the same commitId and
   headerCrc), go to step 3's disk check and touch neither. Otherwise, if
   `manifest.tmp` won, finish its rename: delete `manifest.bin`, then
   rename.
2. **Settle the plan.** The cut run's plan is `pending.bin`, or a valid
   `pending.tmp` when `pending.bin` is missing (2.12.5); a `pending.tmp`
   that wins is renamed into place. It is read now, before step 4 deletes
   any `*.tmp`. So are the private files (2.12.7), each settled by its
   recovery rule: `resume.json` says which partials step 4 keeps.
3. **Look for cut renames** (below). If one may have happened, the run
   stops before it deletes or writes anything, and asks the listener to
   run the OS's disk check (`chkdsk /f` on Windows, `fsck.vfat` on Linux,
   First Aid on macOS) and then to start it again.
4. **Clean up.** Delete everything in `stage/`, every `*.tmp` in
   `/.mstream` and its `thumbs/` folders, every companion the root
   doesn't name, and every file in `resume/` that `resume.json` doesn't
   keep (2.12.8). The private files stay (2.12.7). If there was a plan,
   the last run was cut short: recover (2.12.3).
5. **List** the card. **Resolve the plays** when `/.player` holds a play
   log (2.20.6): map each new play through T and keep the result in the
   software's own store, before a checkpoint (step 9) deletes the tags
   file they map through. Read the server's selection; plan (2.10.2).
6. **Write `pending.bin`** (MSPD, 2.12.5) through `pending.tmp` and a
   rename: the paths this run will delete, the folders it will create,
   the paths it will write.
7. **Delete first.** Ledger files leaving the card go, only when their
   identity still matches. This frees space on a full card; a cut here
   only leaves fewer files.
8. **Copy each file:**
   1. download into `stage/<n>.tmp` (an 8.3 name; n is the op's index in
      the current PEND, in hex), computing qfp, and the MD5 when the
      server's hash is a full digest; a download a later run may continue
      goes to `resume/` instead (2.12.8);
   2. check the MD5 against `hash` when HASH_SAMPLED is clear and the file
      isn't converted (VERIFIED);
   3. close it and rename it into its `/music` path, creating the plan's
      folders (OWNED) as needed;
   4. read back its name, size and fatTime; read its tags (2.7).
9. **Checkpoint** every 500 files or 5 minutes, between two files, and once
   more after the last when a long index step follows (WAVEFORM-INDEX.md 12):
   1. write `tags-<g>.bin` (g = the root's generation + 1) under its final
      name;
   2. write `manifest.tmp` (FINAL clear), delete `manifest.bin`, rename;
   3. delete the previous tags file;
   4. rewrite `pending.bin` with the rest of the plan, through
      `pending.tmp`;
   5. go on in the next generation.
10. **Thumbnails:** for each album whose art is new or changed, write
    `thumbs/<h>/<8 HEX>.tmp`, then delete the old `.565` and rename. Then,
    at every run, check every THUMB folder's file: it exists, is 21,656
    bytes, and its header's pathHash is the folder's; rewrite any that
    isn't. (Whether the art changed is in the software's private state,
    which a cut can leave ahead of the card.)
11. **The indexes,** each under its final name:
    1. **AutoDJ:** when `device.txt`'s `read.mpdj` lists 2, write
       `autodj-<g>.bin` when AUTODJ-INDEX.md 7.3 says so, and otherwise the
       new root names the old one again; when it doesn't, no MPDJ (the new
       root names none);
    2. **Waveforms:** when `read.mpwf` lists 1 and there is a row to write,
       write `waves-<g>.bin` when WAVEFORM-INDEX.md 7.3 says so, and otherwise
       the new root names the old one again; when it doesn't list 1, or there
       is no row to write, no MPWF (the new root names none, and step 13
       collects any old file).
12. **The final commit** is step 9's write and rename with FINAL set; then
    delete `pending.bin`.
13. **Collect:** delete the companions the root doesn't name, thumbnails
    whose folder no longer has THUMB, empty OWNED folders, and the
    partials no plan wants (2.12.8).

**Renames over an existing file:** Rust's `fs::rename` may or may not
replace atomically on a FAT driver (Windows `MoveFileExW` with
REPLACE_EXISTING is not atomic on FAT), so the software deletes the old
file first and then renames. The root rule (2.5.4) makes either outcome
safe for `manifest.bin`. Other files are named so that the old and the
new never share a name, except two: a replaced music file, which the
identity rules catch, and a replaced thumbnail, which step 10's check
catches.

**Cut renames.** A rename on FAT writes the new directory entry and then
removes the old one (FatFs's `f_rename`: `dir_register`, then
`dir_remove`; a PC's driver may do the same). A cut between the two
leaves two entries on one cluster chain. Deleting either one then, or
truncating it, frees clusters the other still uses: the next download
reuses them, and the survivor plays another file's bytes while its size
and time still match. So step 3 looks for the pairs a cut rename leaves:

- a plan's write op n whose `stage/<n>.tmp` and whose target both exist,
  with the same size and the same qfp;
- a file in `resume/` and a plan's write target that both exist with the
  same size and the same qfp (a finished partial's rename: 2.12.8);
- `manifest.tmp` and `manifest.bin` that are one commit (step 1);
- `pending.tmp` and `pending.bin`, a thumbnail's `.tmp` and `.565`, or a
  private file's `.new` and `.json` (2.12.7), that are byte-equal.

A legitimate pair can look the same (a replacement with identical bytes);
it costs one unneeded disk check. A disk check copies cross-linked chains
apart (`chkdsk`) or asks what to do (`fsck.vfat`); the identity rules
handle what is left. The device's own renames follow 2.12.6.

#### 2.12.2 A card pulled during a run

| Pulled during | What the card holds | The device | The software's next run |
|---|---|---|---|
| a download | a partial `stage/n.tmp` | never sees it (a hidden folder) | deletes it (step 4) |
| the rename into `/music` | the old file or the new one | identity mismatch: scans the new one itself | replaces it in place (the plan, 2.12.3) |
| the rename into `/music`, between its two directory writes | the stage file and the target on one cluster chain | reads the target (the new bytes): identity mismatch, scans it | stops for a disk check (step 3) |
| the deletions | some files gone | gone files are absent | plans again |
| a tags file's write | a partial `tags-<g>.bin` nothing names | ignored | deletes it |
| `manifest.tmp`'s write | an invalid tmp | uses `manifest.bin` | rewrites it |
| between deleting `manifest.bin` and the rename | a valid tmp only | uses the tmp | finishes the rename |
| the rename of `manifest.tmp`, between its two directory writes | both names, one commit, one chain | uses either | stops for a disk check (step 3) |
| `pending.bin`'s replacement | `pending.tmp` only | says the last transfer didn't finish | reads the tmp as the plan (step 2) |
| a thumbnail's write | a partial `.tmp` | ignored (wrong name; the header is checked too) | deletes it |
| a thumbnail's replacement, after the old `.565` went | THUMB set, no `.565` | its own cover order (2.14.3) | rewrites it (step 10's check) |
| a resumable download | a partial `resume/<x>.part` | never sees it | keeps it when `resume.json` lists it and it isn't too long, else deletes it (step 4; 2.12.8) |
| a finished partial's rename into `/music`, between its two directory writes | the partial and the target on one cluster chain | reads the target: identity mismatch, scans it | stops for a disk check (step 3) |
| a private file's write (`state.new`) | a torn or whole `.new` beside the old file | never sees either | the valid one with the higher `seq` (2.12.7) |
| between deleting `state.json` and the rename | `state.new` only | never sees it | renames it (2.12.7) |
| that rename, between its two directory writes | both names, one chain | never sees them | stops for a disk check (step 3) |
| the collection | leftovers | ignored | collects again |
| any step, while `run.lock` is held | `run.lock`, with no live lock behind it | never sees it | takes it over and says so (2.12.7) |

**FAT itself:** an interrupted directory or FAT update can leave lost
clusters, and rarely a cross-linked chain. The software SHOULD ask for
the card to be ejected before it is pulled, and MAY offer the OS's disk
check after a cut.

#### 2.12.3 Recovering a cut-short run

The plan (2.12.5) lists each write target with its expected size, and
each folder the run was to create.

- **A write target** whose identity equals the ledger's (the rename never
  happened, or the commit did): nothing to do. Otherwise it is the
  software's half-finished work, which 2.11's plan row lets the software
  replace or delete: a fresh copy **replaces it in place**, never beside
  it (no ` (2)`), or it is deleted if the new plan doesn't want it.
- **A folder op** whose folder exists and isn't OWNED in the ledger was
  made by the cut run: the next commit records it OWNED, and step 13
  removes it when it is empty.
- A listener's own file or folder placed at exactly that path between the
  two runs is the one case this gets wrong, accepted as too rare to
  matter.

#### 2.12.4 The device as the sync agent (a future WiFi sync)

The device's sync task writes `/.mstream` with source 3, following
2.12.1-2.12.3 exactly: the same cardId, the next generation, ORIG rows
from the API, records read from the bytes it wrote, every row's `server`
and the root's SRVS carried forward (2.5.5). It follows the private
files' rules too (2.12.7, 2.12.8): it reads and settles them before its
clean-up, keeps the members of `state.json` it doesn't know, writes them
through `.new`, keeps the partials `resume.json` lists, and takes
`run.lock` (without the PC's OS lock: the card is in one place at a
time). The terminal and the device can then take turns on one card. The
device MUST NOT write `/.mstream` in any other role.

#### 2.12.5 `pending.bin` (MSPD)

- **The header** (headerBytes = 56): the common part, then runId (u64,
  random), baseGeneration (u32) and 4 reserved bytes.
- **Sections:** `PEND`, REQUIRED, stride 16, one entry per op: op (u8: 1
  write, 2 delete, 3 folder: a folder the run will create), flags (u8,
  0), 2 reserved bytes, path (u32, STRS, relative to `/music`),
  expectedSize (u32; 0 for ops 2 and 3), reserved (u32); and `STRS`.
- **Order:** the deletes, then the folders, then the writes, each group
  in canonical order (2.6.8; folders in pre-order).
- **Which file is the plan:** `pending.bin`; when it is missing, a valid
  `pending.tmp`; when both are valid, the one with the higher header
  generation, else `pending.bin` (2.5.4's rule). It is replaced through
  `pending.tmp`: delete, then rename.
- **The device** reads only the plan's presence ("the last transfer
  didn't finish") and MAY say so on the Library tab's status line.

#### 2.12.6 The device's own files (device-internal; for completeness)

- **The scan** appends finished records to `/.player/tags.jnl` every ~100
  files or ~5 s, each chunk with its own CRC; a reboot replays it up to
  the first bad chunk. A compaction writes `tags.tmp`, deletes
  `tags.bin`, renames, then deletes the journal (section 3.3).
- **`library.idx`, `queue.txt`, the thumbnails and `opus.idx`** keep
  today's write-aside-then-rename; when only the tmp is there, it is the
  newest whole file. (`queue.tmp` replaces `queue.txt` only once its size
  on the card is what was written, is kept when its rename fails, and on
  the card the cut rule below holds for it, its twins `queue.xl1`-`.xl9`:
  3.2.2, "The queue's file".)
- **The listening stats** (docs/LISTENING-STATS.md 5.2-5.5; a device
  that keeps them): `/.player/stats.bin` is written as the queue's file
  is. `stats.tmp` replaces it only once its size on the card is what was
  written; when the rename fails the tmp is kept, whole, and the next
  save renames it first. On the card the cut rule below holds for it,
  its twins `stats.xl1`-`.xl9`. Its only-the-tmp check is a real one:
  whole when its frame and every section's CRC hold (and when its major
  is newer, or it holds a REQUIRED section this firmware doesn't know:
  it is renamed, then left alone), torn only when the frame fails its own
  checks, and no verdict (kept) when the card fails the read or the
  file's records are damaged. The per-track rows live in a **base
  file**, `stats-<gen>.bin`, written under a fresh name (never one
  `stats.bin` names) and never replaced: `stats.bin` names it, so the
  rename of `stats.bin` is the one commit point. A base file `stats.bin` doesn't
  name (the one before or after a cut compaction) is removed only after
  the named one checked whole. The stats are primary data, not a cache: the
  device can't rebuild what its trims removed (2.11).
- **This player's playlists** (firmware with the playlists' step 2a,
  2026-12-08; ARCHITECTURE.md, "Playlists"): `/.player/playlists/<id>.txt`,
  `<id>` 8 lowercase hex digits (random, kept for life), a header line
  `mstream-playlist 1 <tracks> <seconds> <untimed> <seq> <name>` and then
  one absolute card path a line. Primary data, not a cache (2.11): made
  on the device, kept nowhere else. A playlist is written aside as
  `<id>.tmp` (4 KB pieces, synced) and renamed (`tagstore::replace()`:
  the cut rule above, its twins `<id>.xl1`-`.xl9`). A tmp alone (a cut
  Save: no `<id>.txt` yet) is settled at the next listing of the folder,
  up to 4 a listing: whole (its header, then exactly the lines it says,
  the last ended), renamed `<id>.txt` and listed; torn, removed; no
  verdict (the card failed the read, or its records are damaged), kept.
  Step 2a wrote only new files: none was ever rewritten, so its
  `replace()` never made a twin; one came only from a cut inside a
  Save's rename (`<id>.txt` and `<id>.tmp` on one chain: the next
  listing renames the tmp `<id>.xl1`, the rule below). *Since
  2026-12-09* (the playlists' step 2b) an add to a playlist and its Undo
  rewrite `<id>.txt`: through `<id>.tmp` (written whole, synced, closed)
  and `replace()`, the old file removed, or renamed to the next twin when
  it shares a twin's chain. A cut between the remove and the rename
  leaves the tmp alone, whole: the next listing promotes it (the new
  file). A tmp beside its `<id>.txt` on a chain of its own (a cut before
  the swap) is removed unchecked: the old file stands. A cut inside the
  rename leaves both on one chain, and the listing (or the add's or the
  Undo's own settle, at once, when its swap fails) moves the tmp to a
  twin, `<id>.xl1`, the file the new one; each listing counts the twins
  left and logs them, and the card wants a disk check (a twin is removed
  only by a settle of its own playlist's tmp, a listing's or a failed
  swap's, and only once it shares no chain: those a disk check parts
  stay, counted, until then). Never torn: test_playlist_files cuts an
  add and an Undo at every step of their writes. *Since 2026-12-09* (the
  playlists' step 2c) a playlist page's edits (a Remove of rows, a move,
  a rename) and the Undo of a Remove or a rename rewrite `<id>.txt` the
  same way, through `<id>.tmp` and `replace()`: the file's own bytes
  copied by offset (a line the library doesn't list kept as it is,
  moving with the line after it, and staying where it was when that one
  is removed), every line ended with "\n", the seq kept; a Remove's Undo
  writes its rows back by the library's paths, each where it was. A
  delete renames `<id>.txt` to `<id>.del` (a leftover `<id>.tmp` settled
  first, a stale `<id>.del` retired), and its Undo renames it back: its
  bytes, its seq and so its place as they were; the Undo of a new
  playlist made from the playlist picker renames it `<id>.del` too,
  while it is as made. The next listing purges every `<id>.del` but the
  one the device's Undo record keeps (up to 4 a listing; the rest wait
  for the next) through `tagstore::retire()`: removed, or renamed to the
  next twin when its chain is still in use, its `<id>.txt`'s, its tmp's
  or a twin's (a rename frees nothing). A new playlist's id is never one
  an `<id>.del` holds. A delete's rename, or its Undo's, cut half way
  (both names on one chain) is settled at once, the `.del` retired to a
  twin and the playlist standing (a retire refused there leaves it to
  the next write, or to a listing once no Undo record keeps it: an
  Undo's that failed so keeps its record); and every write to a live
  `<id>.txt` (an add, an edit, an Undo) first retires an `<id>.del`
  beside it (`io::settleTrash()`), since `replace()`'s remove of the
  old file asks only the tmp and the twins, and would free the chain the
  `.del` still names. Never torn, no chain in use freed:
  test_playlist_files cuts a delete and its Undo at every step (a stale
  `.del` and a half rename's among the starts) and writes after a half
  rename (test_a_half_rename_never_frees_a_chain); test_playlist_rewrite
  cuts an edit and a Remove's Undo at every step. The software doesn't
  read them (2.11's row).
- **`device.txt`** is written through `device.tmp` and a rename.
- **A cut inside one of these renames** (2.12.1, "Cut renames") leaves
  `X` and `X.tmp` on one cluster chain, and the device's next write of
  `X.tmp` (`FA_CREATE_ALWAYS` truncates) would free clusters `X` still
  uses. So when both exist, the device compares their first clusters
  (`FIL.obj.sclust` after `f_open`):
  - different: the tmp is a leftover, deleted as today;
  - equal: the tmp is renamed `X.xl1` (a rename frees nothing); the next
    replacement of `X` renames it to `X.xl2` instead of removing it; the
    device never deletes an `.xl1` or `.xl2` file while it shares its
    first cluster with its twin, and deletes both once they don't (a
    disk check copies cross-linked chains apart). The console and the
    Library row say the card wants a disk check on a PC.
  - The window is two sector writes, and the `LibraryWrite` blocker
    (3.3.5) keeps the power on through it; a brownout or a crash is what
    remains.
- **Only the tmp** (`X` missing: a cut between the remove of `X` and the
  rename) is renamed `X` when its check says it is whole, and removed
  when it says torn. A check that can't run (no memory for it) is no
  verdict: the tmp is kept as it is, and nothing removes it until a
  check runs (the next boot's). For `tags.tmp`, then the only D, the
  compaction is refused meanwhile (the r3 review, 3.3.2).

#### 2.12.7 The software's private files

What the software keeps about a card that no contract file carries and
nothing can derive again (the listener's answers, the card's settings, an
unfinished run's state) lives in private files in `/.mstream`. The device
opens only the names 2.2 gives it (`lib/core/CardRoot`), so these change
nothing on the device; their content is the software's, except where this
section and 2.12.8 say.

**Names.**

- A private file's name is lowercase (2.2) and MUST NOT be one a run
  deletes or the device reads: not `manifest.*`, `pending.*`,
  `tags-*.bin`, `autodj-*.bin` or `waves-*.bin`; not ending in `.tmp` (step
  4 deletes those); not inside `stage/` (step 4 empties it) or `thumbs/`
  (the thumbnails': steps 4 and 13 delete in it); not `stage`, `thumbs` or
  `resume` themselves, the folders' names (a file there would stand in
  the folder's way). `resume/` is 2.12.8's.
- **The names this contract reserves:**

| Name | What it holds |
|---|---|
| `state.json`, written through `state.new` | the card's settings and the software's private state: the card's label and the volume serial it was set up on; its selection (each source's libraries) and settings (layout, conversion, covers, AutoDJ); for a card of a multi-card set, the set and this card's place in it (the set's whole table, on each of its cards); for each of the card's servers, the keys the listener called that server (2.5.1), its manifest's revision when it isn't server 0 (2.10.2), a peer's endpointId (2.5.5); whether albums' art changed (2.12.1, step 10); the play log's posted mark of each (deviceId, epoch) (2.20.6), and its gift ranges: of each (deviceId, epoch), the seqs counted as plays of a card made for someone else, from the first to the last of each time it was so (2.20.6, item 11; absent: none). Its members are the software's, versioned by its `version` |
| `resume.json`, written through `resume.new` | the partial downloads kept for a later run; its members are 2.12.8's |
| `resume/<8 hex>.part` | those partials (2.12.8) |
| `run.lock` | informational: a run is writing the card (below) |

  Any other private name is the software's to choose, under the rules
  above; a file that must survive a cut follows the write rule below.

**Their form.** `state.json` and `resume.json` are UTF-8 JSON text with
no byte-order mark: one object, with at least

- `format`: `"mstream-card-state"` or `"mstream-card-resume"`;
- `version`: the major of its members' schema, an integer from 1;
- `seq`: an integer from 1 (at most 2^53 − 1), one more at each write.

A file is **valid** when it decodes and parses whole as such an object
with its own `format`. Integers that may pass 2^53 (keys, ids) are hex
strings inside them, as in the fixtures (`"0xED901EA3EE763AC7"`). A
writer keeps every member it doesn't know, unchanged, at the top level
and in each object it rewrites: a newer software's. A file whose
`version` the software doesn't know stops it as an unknown major does
(2.4.5): it reads none of it and writes nothing to the card.

**The write**, for `X` = `state` or `resume`:

1. write `X.new` whole (deleting a leftover one first), its `seq` one
   more than the file it replaces;
2. flush it to the card (fsync) and close it;
3. delete `X.json`;
4. rename `X.new` to `X.json`.

**The read**, with the recovery, at step 2 of every run (2.12.1), before
the clean-up:

- only `X.json`: it, when valid;
- only `X.new` (a cut between 3 and 4): it, when valid, and the rename is
  finished;
- both, **byte-equal**: one write seen twice (the rename cut between its
  two directory writes: 2.12.1, "Cut renames"); either is used, neither
  deleted, and step 3 stops for a disk check;
- both, different: the valid one with the higher `seq` (equal: `X.json`).
  When `X.new` wins, steps 3 and 4 are finished; when it loses (cut
  before step 3, or torn), it is deleted;
- neither valid: no private state; the settings are asked again (or
  taken from the software's own cache: the terminal's `cards.json`,
  proposed). An invalid file stays until the next write replaces it.

The deletes and the rename are writes, so only a run makes them; a look
that only reads (a status) takes the same winner and changes nothing.

**`run.lock`.**

- A run creates it before its first other write (after 2.4.5's check),
  writes into it which run it is (JSON: `format` `"mstream-card-run"`,
  `runId` as a hex string, `started` in Unix seconds, `producer` as
  MSMF's; never a host or user name), flushes it, and keeps it open for
  the whole run with an OS advisory lock on the handle (`LockFileEx` on
  Windows, `flock` on Linux and macOS). Another process on the same PC
  that can't take the lock leaves the card alone, and a pulled card shows
  up as a failed operation on the open handle.
- The run closes and deletes it once it has nothing more to write: after
  step 13 (and the checks it makes after it), or when it stops early
  (parked, stopped at a save, refused).
- **Its content is never trusted.** FAT has no lock across PCs. A run
  that finds `run.lock` with no live lock behind it (a crash, a
  force-quit, a pulled card, another PC) takes it over and says so;
  steps 1-4 bring the card back from whatever that run left. It is
  written in place, not through `.new`: a torn one is one with no lock
  behind it.

**Privacy (proposed).** No private file holds a URL, a token, a user
name, a host name or an IP address: servers are named by their keys and
instances (2.5.1, 2.5.5), with a display name the listener can edit,
written only when it doesn't look like an address. Library names are
kept as text. A PC that doesn't know the server can then say whose card
it is, but can't find the server (part 7, T3).

#### 2.12.8 Resumable downloads: `/.mstream/resume/`

A download that a later run may continue (a federation peer's file under
the peer's daily quota, say, whose run is parked until the next day) is
written to `resume/<8 hex>.part` from its first byte, instead of
`stage/<n>.tmp` (2.12.1, step 8). A stage file is named by its op's index
in the current plan, which the next plan renumbers, and step 4 empties
`stage/`; a partial has a name of its own, kept across runs.

- **The name:** 8 lowercase hex digits the software chooses, unique in
  `resume/` (a counter, say), then `.part`.
- **Nothing moves between `stage/` and `resume/`**, either way. A
  conversion is never resumed (mStream's `/transcode` has no Range): it
  goes to `stage/`.
- **`resume.json`** (2.12.7's form and write rule; `format`
  `"mstream-card-resume"`, `version` 1) lists the partials to keep in
  `parts`, an array of objects:

| Member | What |
|---|---|
| `name` | the file's name in `resume/` (`0000002a.part`) |
| `server` | the server its bytes come from, by the fields of an SRVS entry (2.5.5): `serverInstance` (UUID text, `""` unknown), `serverUrlKey` and `parentKey` (hex strings, `"0x0"` none), `peerId` (0 none). Not by its index, which a commit may renumber |
| `serverPath` | mStream's `filepath` on that server |
| `size` | the size the file will have: the manifest's (or the listing's) `file-size` |
| `etag` | the ETag the server gave for those bytes (`""` none) |
| `modified` | mStream's `modified` for the file, epoch ms |
| `have` | how many leading bytes of the partial were flushed to the card before this `resume.json` was written |

  A partial is listed only once its first `have` bytes are flushed, and
  its bytes after `have` are never trusted.
- **Step 4 keeps** a file in `resume/` exactly when the `resume.json`
  settled at step 2 lists its name and its size is at most the entry's
  `size`. Every other file there goes (an unlisted one, a longer one,
  any folder with what it holds). These are local facts only: the server
  isn't read until step 5. The next write of `resume.json` drops the
  entries whose file is gone.
- **At fetch time** (step 8) a partial goes on only when its entry is
  sound (`have` an integer from 0 to `size`, `etag` a string) and the
  server's entry still names the same file: the same serverPath on the
  same server (2.11's test), `file-size` equal to `size` and `modified`
  to `modified`; otherwise it starts over (an unsound entry's file was
  kept by step 4 all the same, which looks at names and sizes only). The
  software cuts it back to the smaller of its size and `have`, then asks
  for the rest with `Range: bytes=<that>-` and `If-Range: <etag>` (with
  no ETag, the HTTP date of `modified`). A 206 continues it; a 200 means
  the server's file changed, and the partial starts over from that
  response's first byte. qfp and the MD5 (step 8) cover the whole file,
  the kept bytes read back from the card.
- **A finished partial** is checked as a stage file is (step 8.2),
  renamed straight into its `/music` path (the file it replaces deleted
  first) and read back (step 8.4); its entry goes at the next write of
  `resume.json`. Step 3 looks for the pair a cut in that rename leaves:
  a file in `resume/` and a plan's write target with the same size and
  qfp (only the write ops whose expectedSize is the partial's size need
  a look).
- **Parking.** A run that stops for a quota keeps the file's partial
  listed, writes a checkpoint (step 9) and keeps `pending.bin`, so the
  next run takes up the plan and the partial.
- **Collect** (step 13): a partial no plan wants any more (its file
  written, gone from the selection, or changed on the server) is deleted
  and its entry dropped.
- **The device never reads `resume/`.** A partial's bytes take the card's
  free space while they wait.

### 2.13 AutoDJ: `autodj-<gen>.bin` (MPDJ v2)

#### 2.13.1 What it is, and where it is specified

- An optional companion of a commit: for each recording on the card that
  has an embedding (a row), a list of up to k similar recordings (169 by
  default) with their scores, in a fixed 256- or 512-byte slot (512 at the
  default k) that the device reads in one sector; beside the slots, each
  row's BPM, key and artist key (DJRF), and a map from each card file's
  path hash to its row (DJPH). The software builds it from
  mStream's embeddings (pulled through
  `/api/v1/discovery/local/embeddings`, or later a bulk route: part 4, A2).
- **Its format is specified apart, in docs/AUTODJ-INDEX.md** (MPDJ major
  2, 2026-10-13): the header and the sections, the exact neighbour rule and
  the selection, the selection signature, when to write a file, the
  reader's checks, the sizes, the device's engine (informative), the test
  vectors, and the planned codes of a later minor. Both sides follow it;
  this section keeps only what ties the file to the rest of the contract.
- **It replaces the MPDJ v1 draft** this section held from 2026-10-07
  (headerBytes 96; DJRW, DJNB and a 12-byte DJPH; the signature
  `MPDJ-SEL 1`). Nothing ever read v1, and released firmware 0.8.0-0.10.0
  advertised it without reading it (2.15). AUTODJ-INDEX.md Appendix B
  lists the changes.

#### 2.13.2 The keys both sides share

AUTODJ-INDEX.md 2.4 and 5.3 give them in full; nameKey is 5.4's.

- **The primary file** of a row is its card file with the smallest path
  hash, and **its record** is that file's RECS record in the tags file of
  the same commit (2.6.4-2.6.5). Every key and filter value of the row
  comes from that record: the title (the run's field 0), the artist
  values (field 1), bpm10, camelot and BPM_ANALYSED.
- **The song key** is `nameKey(artist display) + "|" + nameKey(title)`,
  the artist display being the values trimmed of White_Space, the blank
  ones dropped, and several deduplicated by nameKey and joined with ", ".
  A **blank title** (absent, empty or White_Space only) gives **no song
  key**: such a row is never "the same song" as another. No title is ever
  taken from the file name.
- **artistKey** is the low 32 bits of the FNV-1a 64 of the nameKey of the
  **first non-blank** artist value, 0 when there is none. A device that
  keys a track without a row (for its artist cooldown, from the record it
  chose for that track, 2.9) MUST use the same function, so that a track
  with a row and one without compare alike; a device need not key such
  tracks at all (AUTODJ-INDEX.md 2.4: the Core2's Auto DJ doesn't, so
  they add nothing to its artist cooldown).

#### 2.13.3 The selection signature

The 16 bytes at the header's offset 64, and the root's COMP `key` (2.5.3):
the first 16 bytes of a SHA-256 over a text that names the rows, their
vectors, the model, the metric, k, the selection and the same-song groups
(AUTODJ-INDEX.md 6). Equal signatures mean equal lists. The device never
computes it; it compares bytes.

#### 2.13.4 Its tie to the root, the gaps, the licence

- **The root** names the file in COMP with its signature as `key`; the file
  is valid only when the root names it, it validates and the keys agree
  (2.5.3). When to write a new file, and when to name the old one again,
  is AUTODJ-INDEX.md 7.3. The software writes MPDJ v2 only when
  `device.txt`'s `read.mpdj` lists 2 (2.15); otherwise the root names no
  MPDJ.
- **Gaps:** the listener's own files, and tracks not yet embedded, have no
  row. With one of those as the anchor, AutoDJ uses **random with
  filters**, narrowed to the data that is resident:
  - the anchor's BPM and key come from its chosen record (one read of its
    record at pick time);
  - candidates are filtered by the BPM and key of their DJRF records, the
    only per-track filter data in PSRAM (3.5); candidates without a row are
    eligible only when the anchor has neither BPM nor key;
  - no genre filter: genres aren't resident (no Genres view yet);
  - a card with no MPDJ at all, or an absent one, gets plain random.

  **As built on the Core2** (2026-10-14, docs/AUTODJ.md), narrower still;
  nothing of it asks anything more of a writer:
  - a track without a row never steers: it is no anchor and no pin, and
    the session goes on from the tracks with rows around it;
  - when no anchor has a list (every track so far without a row, or their
    slots damaged), the pick is random over the index's rows: 64 draws
    among the rows that map to a library track, classed by the cooldowns
    and, with BPM continuity or Harmonic mixing on, by their DJRF BPM and
    key against the playing track's row (none for a track without one)
    and the session's key anchor, then one uniform draw. No record is
    read at pick time;
  - while the index is joined a track without a row is never picked;
    while the join is under way the pick waits for it; with the join
    away (given back to a library update's memory check, retrying after
    a read error, short of memory) or none usable (no MPDJ, absent,
    broken, or a library over 65,534 tracks) the picks are random
    library tracks by id, any track.

  A per-track filter block in `library.idx` (bpm10 and camelot, about
  4 B per track, 80 KB at 20k) would widen this to every file; it is on
  the firmware's backlog (part 7, U15), not in the 3.5 budget.
- **Licence.** The embeddings come from a CC BY-NC-SA 4.0 model
  (mStream's `discovery-features-lib.js`), so the index is derived data
  under that licence. The file's `license` and `attribution` strings carry
  it: for `effnet-discogs` version 1, the exact strings of AUTODJ-INDEX.md
  4.1 (the embeddings route gives only the model's id and version).
  Personal use on the device is fine; no index goes into the firmware, a
  release, the test fixtures or a card made for others (the fixtures are
  synthetic, AUTODJ-INDEX.md 12.5). mStream's rule that discovery is never
  gated by or bundled into a paid offering holds here too.

### 2.14 Covers

#### 2.14.1 Transfer thumbnails: `/.mstream/thumbs/<h>/<8 HEX>.565`

- **Format:** the device's existing **MPTH v1** (`thumbfile` in
  `lib/core/ThumbCache.h`), byte for byte, so the device reads them with
  today's code.
- **Key:** the **album folder's** path hash (2.3.3), for example of
  `/music/Artist/Album` (the device's own thumbnails key on the cover
  file's path; a transfer thumbnail needs no cover file on the card).
- **The album folder** is the device's (`LibraryIndex`'s `Album.folder`):
  the folder at depth 2 below the file's root (the longest LIBR root
  that contains it, else `/music`: 2.8.6); a file at depth 0 or 1 has
  its own folder. Deeper folders belong to that album, so
  `/music/Artist/Album/CD1/01.flac` takes `/music/Artist/Album`
  (B1F7E69FBD466B59), not `.../CD1` (D9FA96D903A5A10C), and a loose
  `/music/Artist/x.mp3` takes `/music/Artist` (4296E8541CC39B71).
- **A clash of the 32-bit name:** when two album folders' hashes share
  their upper 32 bits, only the folder with the smaller full hash gets a
  thumbnail and THUMB; the other falls to the device's own cover order.
- **Name:** the hash's upper 32 bits as 8 uppercase hex digits, in the
  folder named by its first hex digit: `/music/Artist/Album` hashes to
  B1F7E69FBD466B59, so its file is `thumbs/B/B1F7E69F.565`. 8.3 names,
  so no long-name entries slow the folder.

| Off | Size | Field |
|---|---|---|
| 0 | 4 | magic `MPTH` (the u32 0x4854504D) |
| 4 | 2 | version 1 |
| 6 | 1 | flags: 0 (bit 0, "no picture", is the device's own marker; the software never writes it: no art, no file) |
| 7 | 1 | 0 |
| 8 | 8 | pathHash: the folder's full FNV-1a 64 (a reader checks it, so a clash of the 32-bit name reads as a miss) |
| 16 | 4 | sourceBytes: the size of the image it was made from (informational) |
| 20 | 4 | 40 \| 96 << 16 (the two sizes; a reader checks it) |
| 24 | 3,200 | 40 × 40 pixels |
| 3,224 | 18,432 | 96 × 96 pixels |

- The file is **21,656 bytes**.
- **Pixels:** big-endian RGB565, `(R >> 3) << 11 | (G >> 2) << 5 | (B >> 3)`,
  high byte first; rows top to bottom; **centre crop** (scale until the
  shorter side fills, crop the longer side evenly); an area-averaging
  (box) downscale. mStream's bundled ffmpeg makes the same slots with
  `scale=96:96:force_original_aspect_ratio=increase,crop=96:96 -pix_fmt rgb565be`
  (MEASURED, metascan section 5.6); the terminal's `image` crate can too.
- **The software sets THUMB** on the album folder in FOLD for each
  thumbnail it writes, checks every THUMB folder's file at every run
  (2.12.1, step 10), and removes thumbnails whose folder lost the flag
  (step 13).

#### 2.14.2 The source image: folder first, as the device would choose

So that a transfer thumbnail shows what the device itself would have
shown, the software elects the source by the user's folder-first rule,
looking where `LibraryIndex::albumCover()` looks: the album folder
(2.14.1), else the folder of the album's first track in canonical order
(2.6.8: for disc subfolders, `CD1`):

1. **That server folder's image**, ranked as the device ranks them:
   `cover`, then `folder`, then `front` (`.jpg` or `.jpeg`, any case),
   then the largest other `.jpg`. PNG and progressive JPEG are fine here:
   the PC decodes them. Today the folder can't be listed through the API,
   so the software probes the named files with `HEAD /media/<vpath>/<dir>/<name>`;
   a listing (part 4, A4) makes the ranking exact.
2. **Else** the most common `album-art` among the album's tracks,
   fetched with `GET /album-art/<file>` (the full image, not the `zl-`
   and `zs-` copies). That is mStream's choice: embedded art first by
   default (`albumArtPriority: 'metadata'`), or an online lookup.
3. **Else** no thumbnail.

**A federation peer's albums** (a row whose server is a peer: 2.5.5)
are the one deviation (proposed): the software MAY fetch item 2's image
as the `compress=l` copy (mStream's `zl-`, at most 256 px, plenty for a
96 × 96 thumbnail) through the parent's art proxy, to spare the peer's
daily quota, which counts every byte the peer serves. Item 1's probes
cost quota too: through the parent's stream proxy a `HEAD` may fetch the
whole file (ESTIMATED), so there the software probes with `GET` and
`Range: bytes=0-0`, or skips item 1.

#### 2.14.3 The device's cover order for an album

1. **The transfer thumbnail**, when the album folder (2.14.1) has THUMB
   in a valid T, the file reads back as MPTH v1 with the folder's hash,
   and neither the album folder nor its first track's folder holds **a
   cover image the ledger doesn't list** (a `.jpg` the listener added by
   hand wins, by step 2).
2. **The folder image** of the album folder, else of its first track's
   folder (`LibraryIndex::albumCover()`), through the device's own
   thumbnail cache (`/.player/thumbs`, keyed by the image's path), else
   decoded: `cover`,
   `folder`, `front`, then the largest other `.jpg` (`LibraryIndex::imageRank`;
   `Thumbs.cpp`'s `pickLargest()` when more than one other `.jpg`). Today's
   behaviour.
3. **The embedded JPEG** (milestone L6): the picture of the first track, in
   album order, whose chosen record has `picOffset` and `picMime` = JPEG;
   read from `picOffset` as its `picCoding` says (2.6.4: raw,
   unsynchronised, base64 across Ogg pages, APEv2), decoded by the
   existing baseline decoder.
4. **The placeholder.**

PNG and progressive JPEG are not decoded on the device; a transfer
thumbnail covers them, since the PC decodes any format.

### 2.15 `/.player/device.txt`: what the firmware reads

The `/.player` file the software relies on, with the play log (2.20).
ASCII, LF line ends (a reader tolerates CRLF), one `key=value` per line;
unknown keys are ignored. The device rewrites it at boot when its content
would change.

```
contract=1
firmware=0.12.0
read.msmf=1
read.mptg=1
read.mpdj=2
read.mpwf=1
read.mpth=1
codecs=mp3,flac,opus
extensions=mp3,flac,opus
max_rate=48000
max_channels=2
history=1
```

- `read.*` lists the majors the firmware reads, separated by commas; a
  reader ignores spaces in an item and skips an item that isn't a number.
  Firmware 0.8.0-0.10.0 writes `read.mpdj=1`, though it reads no MPDJ;
  from 0.11.0, which ships the AutoDJ engine, the firmware writes
  `read.mpdj=2` (a development build between them wrote `read.mpdj=`,
  none). `read.mpwf=1` comes with the first firmware that opens the waveform
  index (2.21): a firmware before it writes no such key, which reads as none.
- `codecs` lists what it decodes; `extensions` the file extensions its
  walk lists as audio (any case). The device recognises audio by
  extension, not by content, so both matter.
- `history` lists the majors of the play log (2.20) the firmware writes:
  `history=1` from 0.14.0, the firmware that keeps it (3.10), the key
  last; missing or empty, it keeps none (0.13.0 and older write no key;
  the example above is the fixtures' `golden/device.txt`, whose
  `firmware` value is a sample). It tells the software that this player logs
  plays, so its clock is worth setting; the software reads the log files
  whatever the key says (an older firmware's log stays on the card), each
  slot by its own major (2.20.7).
- **The software** writes the newest major of each format that the device
  lists, and converts (or skips) anything not in `codecs`, or above
  `max_rate` or `max_channels`. A card file's extension MUST be one of
  `extensions` (2.8.3, step 3). **MPDJ and MPWF are the exceptions:** the
  software writes MPDJ v2 only when `read.mpdj` lists 2, and no MPDJ
  otherwise (AUTODJ-INDEX.md 7.4): no reader of v1 exists. It writes MPWF v1
  only when `read.mpwf` lists 1, and no MPWF otherwise (WAVEFORM-INDEX.md
  7.4): firmware before it ignores the file, which only costs the card
  space. So a card gets its first one after that firmware has run once with
  the card in.
- **No file** (a new card, or firmware before this design) means
  `read.*=1` except `read.mpdj` and `read.mpwf`, which are none, no
  `history`, and `codecs=mp3,flac`, `extensions=mp3,flac`, `max_rate=48000`
  and `max_channels=2`. Firmware 0.7.0 plays Opus but can't say so; the
  software MAY ask the listener rather than convert.
- **A key missing** from a file reads as its no-file value; a key with an
  empty value (`read.mpdj=`) says "none"; a key given twice reads as its
  last. The `contract` line is what makes a file a `device.txt`: a file
  without one reads as no file, and a reader reads the keys it knows
  whatever the contract number says.

### 2.16 Compatibility summary

| Situation | Outcome |
|---|---|
| The device meets a newer major | That file is absent: no transfer data, the device scans the card itself. Slower, never wrong. `device.txt` lets the software avoid it |
| The device meets a newer minor | It reads the prefix it knows; new sections and fields are skipped |
| The software meets any contract file of a newer major (2.4.5) | Refuses to write; says it needs an update |
| The software meets an older major | Reads it if it still can, and rewrites everything in the newest major the device reads |
| An unknown REQUIRED section | The file is absent |
| An unknown COMP kind | Ignored |
| An unknown flag bit | Ignored |
| An unknown enum value | As 2.4.5's table says for that field |
| Firmware with no `device.txt` | The software writes v1 of everything, and no MPDJ or MPWF (2.15) |
| Damage (any CRC) | That file is absent; a damaged root means no transfer data. A read the card fails is no damage: it says nothing of the file (3.2.2). One MPDJ slot whose own CRC fails is the exception: only that slot is unused (AUTODJ-INDEX.md 8.5); so is one MPWF slot, where only that lookup misses (WAVEFORM-INDEX.md 8.3); so is MSMF's ACKS, which is then ignored (2.5.6), and so is a play slot, which is skipped (2.20.6) |
| A new string field | Appended to the run; older readers stop at the fields they know |
| A card filled from several servers (SRVS, ORIG's `server`) | The device: no change, it reads neither. The software: each row is paired and guarded with its own server (2.5.5, 2.11) |
| The play log (2.20) and ACKS (2.5.6) | Firmware before the log: writes none, and skips ACKS. The software: reads the log whatever `device.txt` says; skips and counts a slot of a newer major or an unknown kind; writes ACKS only with a run's commits |
| The waveform index (2.21) | Firmware before it: ignores the COMP entry and never opens the file. A bad entry or file costs only itself. Software that doesn't know MPWF: drops the entry at its next commit, and the file stays until a newer run's clean-up (WAVEFORM-INDEX.md 9) |
| The mood tail (2.6.4) | Firmware before it: reads each record's 72 bytes and skips the rest. A bad tail costs only that record's scores; rows under 80 bytes have none. Software that doesn't know it: drops the tails when it rewrites T (2.4.5), and the next newer run derives them again |

### 2.17 Conformance (no device needed)

Both implementations test against shared fixtures, kept in the player
repo in `test/fixtures/card/` (built in N1, under CC0 as proposed so
mstream-terminal and mStream can copy them; part 7, U18) and mirrored
into mstream-terminal. They are `vectors.json`, `moods.json`,
`libraries/*.json` (the descriptions), `golden/` (what a writer makes of
each) and `hardening/` (with `index.json`), made by
`tools/card_fixtures.py`, an implementation
of this part apart from the player's C++, and frozen: its `--check` fails
on any difference. The folder's README says how to read them.

1. **The vectors** of 2.18, as data files both test suites read.
2. **Writer equality.** A JSON description of a small library (folders,
   files, sizes, stamps, tag values, ledger fields, and every value a
   writer would otherwise choose: ids, times, generations) goes into both
   writers. The C++ writer (host-built, `lib/core`) and the Rust writer
   MUST produce byte-identical MPTG files (2.6.8), and the same for MSMF,
   MPDJ, MPWF, MSPD and MPTH (an MPTH from given pixels: the scaling filter
   isn't pinned, and PCs' JPEG decoders differ anyway). The C++ writers
   predate 2.5.5 and make the goldens of one server only (`server` 0, no
   SRVS): the player's tests check that their bytes for the two goldens
   of several servers differ from them there alone. The device writes no
   `/.mstream` until it syncs itself (2.12.4), which needs them. Tag
   values go in raw: each writer applies 2.3.6 and sets TRUNCATED. MPDJ's
   fixtures (AUTODJ-INDEX.md 13) use small synthetic embeddings (no real
   index: 2.13.4's licence), with ties at the floor and at a stride,
   same-song groups, title-less rows and a float32 trap. MPWF's
   (WAVEFORM-INDEX.md 13) use made-up peaks, with exact ties for the
   rounding and a file of skewed hashes for the lookup.
3. **Reader parity.** A corpus of synthetic audio files (no real
   library's files) goes through the software's reference reader and the
   device's TagScan built on the host. Their records MUST be field-equal,
   with durationMs within ±100 ms (lofty applies no MP3 encoder-delay
   trim, the device does: about 25-50 ms) and FROM_API and BPM_ANALYSED
   fields excluded. The corpus includes multi-value frames, APE plus
   ID3v1 without ID3v2, ID3v1 filling a blank ID3v2 field, bad UTF-8,
   odd-length UTF-16, ISO-8859-1 bytes 0x80-0x9F, v2.4 tag-level
   unsynchronisation, non-syncsafe v2.4 sizes, a FLAC with a front ID3v2,
   Opus R128 gains, pictures behind large frames, an Opus picture across
   several pages, a compressed and an encrypted APIC frame, and 2.18's
   number strings in every numeric field.
4. **Reader hardening:** truncation at every byte, a flipped bit in every
   section, offsets out of range, strings with no NUL, counts that
   disagree, and every structural check of 2.4.3 broken with valid CRCs
   (a folder that is its own parent, records in path-string order, a
   wrong firstRecord, an unsorted DJPH, a slot that lists its own row):
   all make the file absent, with no crash and no endless loop (one MPDJ
   or MPWF slot whose own CRC fails is the exception the device reads past:
   AUTODJ-INDEX.md 8.5, WAVEFORM-INDEX.md 8.3). Fuzzed on the host. The
   shared `hardening/` folder has a file for each check of 2.4.3, of
   AUTODJ-INDEX.md 8 (13.6 there) and of WAVEFORM-INDEX.md 8 (13.5 there),
   so a reader that skips one fails there.
5. **The builder** (host test): a walk listing plus T plus D gives the
   expected `library.idx` checksum; a card filled by the software and the
   same files scanned by the device give the same index (the research's
   M7 test, on the host) apart from each track's source and its length:
   the two producers' lengths may differ by up to 100 ms (item 3), so a
   track's length in whole seconds may differ by one; the skew rule:
   every stamp shifted by +3,600 s still matches, three shifted files
   don't make a skew.
6. **Crash safety** (host, a fake file system that can stop at any
   write, whose rename is two directory writes, new entry first): every
   cut point of 2.12.1 leaves a card the device reads as the old or the
   new commit, the next run brings it to the planned state, and no cut
   ever leads to a cluster chain being freed while an entry still uses
   it (2.12.1's "Cut renames", 2.12.6).
7. **The play log** (2.20), made with `tools/playlog.py`, its reference
   reader and writer. `plays/log.json` is one device's script on the
   fixture card (a cap of 4 slots a file, so the rotation shows: two
   epochs, an NVS erase, a trim by ACKS, a drop note); the device's
   writer MUST make `plays/golden/<snapshot>/`'s files of it byte for
   byte. `plays/index.json` lists the reader's cases (a torn slot, a cut
   append's tail, a newer major, an unknown kind, a rotation's twins, a
   conflict, one at the log's end, unusable slots, two devices, unknown
   enums, dating across an uptime wrap), each with the plays' ids and
   the counts the software's reader MUST find. The cuts inside a
   rotation and the twins they leave (2.20.2) are the model's, tested in
   `tools/test_playlog.py`, for the device's host tests to follow (item
   6). `golden/manifest-acks.bin` is a root with ACKS (2.5.6), and the
   `msmf-acks-*` hardening files roots that read whatever their ACKS
   holds.
8. **The waveform index** (2.21), made with `tools/mpwf.py`, its reference
   reader and writer. `golden/manifest-waves.bin` is a root that names all
   three companions, and the `msmf-waves-*` hardening files roots that read
   whatever their MPWF entry holds, but for the two whose name breaks a
   string rule (`vectors.json`'s `mpwf.rootRow` says what a reader takes
   from each).
9. **The mood filters** (2.6.4's tail, 3.4.3's word), made with
   `tools/moodfilter.py`. `golden/tags-moods.bin` is what a writer MUST
   make of `libraries/tags-moods.json`, whose records carry mStream's
   scores (`scores`, in `MOOD_COLUMNS` order, or null for no row): full,
   no row, NULL heads, all NULL, ties, the float traps and MOOD-FILTERS.md
   5.7's track. `moods.json` holds the value rule, the tails a reader
   takes or refuses, about 40 rows with their tails, words and the
   predicates that hold at each level, filters and albums. The hardening
   files `mptg-moods-longer` (rows of 88 bytes), `mptg-tail-invalid` (a
   bad tail of each kind) and `mptg-stride-76` (no tail) all read, with
   the same records as their golden; a reader that predates the tail reads
   them by its 72-byte prefix. `tools/test_mood_vectors.py` runs mStream's
   own predicate text (`src/api/mood-filter.js`, its commit named) in
   SQLite over every row and filter, and the word must agree with it.
10. **The listening stats** (`stats/`, made with `tools/statsref.py`;
    docs/LISTENING-STATS.md): the device's own files (2.12.6), which no
    software reads; a mirror MAY leave them out.

### 2.18 Conformance vectors

Both implementations MUST agree on every vector below; they go into the
fixtures as data (2.17, item 1). The hashes, digests and bytes were
recomputed for this revision with a short Python check; the rule vectors
follow from the sections cited.

**Checksums and hashes** (2.3.2, 2.3.3, 2.5.1):

| Input | Result |
|---|---|
| CRC-32 of ASCII `123456789` | 0xCBF43926 |
| FNV-1a 64 of the empty string, `a`, `/music`, `/music/Artist/Album`, `/music/Artist/Album/01 - Title.mp3`, and `Café` in NFC and NFD | 2.3.3's table |
| FNV-1a 64 of `/music/Artist` | 4296E8541CC39B71 |
| FNV-1a 64 of `/music/Artist/Album/CD1` | D9FA96D903A5A10C |
| A card that stores the folder as `Music` | still hashes as `/music`, 75DC8A6A38687865, never as `/Music`, 359C71D0AA7DCAC5 |
| serverUrlKey of `HTTP://Music.Example:3000/` (normalised: `http://music.example:3000`) | ED901EA3EE763AC7 |

**qfp** (2.3.5), of files whose byte i is i & 0xFF:

| Size | qfp | What it tests |
|---|---|---|
| 0 | A8C7F832281A39C5 | no head, no tail |
| 100 | B708DC48BA0A842D | head only |
| 4,096 | 636A94FE9C19DC15 | head only, full |
| 4,097 | A76BF84EC13A75BC | a 1-byte tail |
| 5,000 | C8E651224ADA889C | a short tail |
| 8,192 | A9383C4532F6F525 | head and tail meet |
| 8,193 | D70E2B23544A7444 | one byte between them, unread |
| 10,000 | F17B194EF7F5F338 | a gap |

**FAT time** (2.3.4):

- 2026-10-07 14:30:42 is 0x5D4773D5; 15:30:42 is 0x5D477BD5; their W
  differ by 3,600.
- 14:30:43 is also 0x5D4773D5: the seconds are halved, rounded down.
- 0x5C0773D5 (month 0) is invalid, like 0: it never matches by time.

**The skew rule** (2.3.4), over pairs whose sizes match:

- 20 pairs, all at Δ +3,600: D = +3,600; all 20 match.
- 7 pairs at +3,600 and no others: no skew (fewer than 8); qfp decides.
- 10 of 30 pairs at +3,600 (the other 20 at 0): no skew (fewer than
  half).
- 20 pairs at +2: no skew (not a multiple of 900).
- 10 pairs at +3,600 and 10 at −3,600: D = −3,600 (equal counts and
  equal |D|: the negative wins); the +3,600 files go to qfp.
- A pair with a recorded or observed 0, or an invalid stamp: left out of
  the pairs, and it never matches by time.

**Bytes** (2.3.1, 2.14.1):

- `MPTG` is the bytes 4D 50 54 47, the u32 0x4754504D; `MPTH` is
  0x4854504D.
- The thumbnail of `/music/Artist/Album` (B1F7E69FBD466B59) is
  `/.mstream/thumbs/B/B1F7E69F.565`, 21,656 bytes; its bytes 0-15 are
  `4D 50 54 48 01 00 00 00 59 6B 46 BD 9F E6 F7 B1` and bytes 20-23
  `28 00 60 00`.
- serverInstance `00112233-4455-6677-8899-aabbccddeeff` is stored as
  `00 11 22 33 44 55 66 77 88 99 AA BB CC DD EE FF`.
- The audio hash `0123456789abcdef0123456789abcdef` is stored as the 16
  bytes `01 23 45 67 89 AB CD EF 01 23 45 67 89 AB CD EF` (ORIG's
  audioHash, 2.6.6).
- autodj-00000029's selection signature (AUTODJ-INDEX.md 6) is stored as
  `AF 47 52 82 9A A5 0A FA 2B 5F 2E 6A EC C5 6D 59`.

**The AutoDJ index** (AUTODJ-INDEX.md 13.3): its vectors are
`vectors.json`'s `mpdj` group: the levels of cosines (half away from
zero, the float32 trap's pair), the slider's least levels, slotBytes and
headerBytes, the strided ranks, a slot's seeded CRC, autodj-00000029's
selection signature with its text and its vectors' digest, device.txt's
cases, and the float32 trap.

**The waveform index** (WAVEFORM-INDEX.md 13.3): its vectors are
`vectors.json`'s `mpwf` group: the names and sizes, the bars' ranges and
values (the ties that round up among them), a slot's seeded CRC, the section
CRC's constants, each step of the lookup and the rows it reads, two sets of
hashes with their reads summed, the row limit, device.txt's cases, when a
commit writes a new file, and what a reader takes from a root's entry.

**Canonical order** (2.6.8, 2.4.3):

- Sibling names `A`, `A B`, `A-`, `B`, `a`, `É` sort as
  A < A B < A- < B < a < É (`41` | `41 20 42` | `41 2D` | `42` | `61` |
  `C3 89`).
- `A/x.mp3` comes before `A B/y.mp3`. A file whose records are in
  path-string order is absent; so is one with a folder that is its own
  parent.

**String runs** (2.3.6, 2.6.5):

- Title `T` only: the run is `01 54 00`.
- Artist `A` only: `02 00 41 00`.
- No field: strings = 0.
- Artist values `X`, `X`, `Y` only: `02 00 58 1F 59 00`.
- `A<TAB>B` is stored as `A B`.
- A 300-byte ASCII title is stored as 255 bytes, TRUNCATED set; 254 ASCII
  bytes and then `é` are cut to 254 bytes, TRUNCATED set.
- Five 204-byte artist values: four kept (819 bytes), TRUNCATED set.
- Values of 255, 255, 255, 250, 10 and 1 bytes: the first four kept
  (1,018 bytes); the 10-byte value ends the list and the 1-byte value is
  dropped with it; TRUNCATED set.

**Numbers** (5.3):

- ReplayGain `-6.785 dB` is −679; `1.005 dB` is 101 (exact decimal: f64
  arithmetic gives 100.49999… and 100, which the rule forbids); `-6.5 DB`
  is −650; `-400 dB`, `inf` and `1e2` are absent.
- R128 gains: −1312 gives −13; 32 gives 513; 0 gives 500; −5888 gives
  −1800.
- Peaks: `0.988567` is 9886; `7` saturates at 65,535.
- BPM: `120.5` gives bpm10 1210; `19.5` gives 200; `300.5`, `0x78` and
  `120 BPM` are absent.

**Servers** (2.5.5, 2.6.6, 2.11; `vectors.json`'s `servers`, over the
goldens `tags-00000007.bin` and `manifest-servers.bin`):

- ORIG's `server` is a row's bytes 74-75, little-endian: server 2 is
  `02 00`, server 258 is `02 01`; bytes 76-79 stay 0. A card filled from
  one server has `00 00` there in every row.
- Peer 3 of the server at `http://music.example:3000` (parentKey
  ED901EA3EE763AC7), its instance unknown, is the SRVS entry of 16 zero
  bytes, 8 more (serverUrlKey 0), then
  `C7 3A 76 EE A3 1E 90 ED 03 00 00 00 01 00 00 00`.
- On that card (its root's serverUrlKey ED901EA3EE763AC7, its instance
  unknown; server 1 at `https://second.example/mstream`, its instance
  known; server 2 that peer 3; server 3 peer 1 of server 1), the
  software reading:
  - `http://music.example:3000`: server 0 is the same, server 1
    unknown, server 2 unknown (a peer isn't its parent), server 4 (no
    such entry) unknown;
  - another URL of the same server: server 0 unknown, until the
    listener has called the two the same server: then the same;
  - peer 3 through `http://music.example:3000`: server 2 the same;
    peer 4: unknown; peer 3 through `https://second.example/mstream`:
    unknown; peer 3 through another URL of the root's server: unknown
    (the root's instance is unknown), until the listener has called the
    two the same server: then the same;
  - `https://second.example/mstream` with another instance known:
    server 1 different, whatever the key; any URL with server 1's
    instance: the same;
  - peer 1 through `https://second.example/mstream`: server 3 the same;
    through any URL whose server has server 1's instance: the same;
    through `https://second.example/mstream` when the server there has
    another instance: unknown (not its parent), whatever the key.
- An SRVS entry that breaks a writer rule (the root's own server again,
  by key or by instance; two entries for one server, by instance, by
  URL key or as one parent's peer; a peer with no parentKey or peerId,
  or with a URL key; an entry without PEER with no URL key, or with a
  peerId): its server is unknown, though its fields alone would pass;
  the root stays valid (hardening `msmf-srvs-rules`, present) and the
  other entries test as before. A reserved flag bit breaks no rule; a
  peer whose parent has no rows on the card passes by parentKey's key
  rule (`servers.brokenEntries`).
- The golden's two files with one serverPath on two servers: the lower
  server index has the name (`Both/One.mp3`), though its mStream id is
  the higher (2.8.3, step 6).

**Private files** (2.12.7, 2.12.8; `vectors.json`'s `privateFiles`, the
software's):

- `state.json`, `state.new`, `resume.json`, `resume.new`, `run.lock`,
  `resume/0000002a.part` and `notes.txt` are private names;
  `State.json`, `state.tmp`, `tags-backup.bin`, `manifest.json`,
  `pending.txt`, `stage/keep.bin`, `thumbs/state.json`,
  `resume/notes.txt`, `resume/0000002A.part`, and a file named `stage`,
  `thumbs` or `resume` are not.
- The read: `state.json` at seq 3 and `state.new` at 4: the new one; the
  run deletes `state.json` and renames, and the next write's seq is 5.
  The two byte-equal: either is used, neither deleted, a disk check.
  Equal seqs, other bytes: `state.json`. A torn file loses to a valid
  one; neither valid: no private state. A version 2: the software
  stops. A byte-order mark, a seq that is a string, 0, or 3.0, a member
  named twice, `NaN`, another `format`: invalid.
- Step 4 over a listing deletes the companion the root doesn't name, a
  `manifest.tmp`, `stage/`'s files, a thumbnail's `.tmp`, and in
  `resume/` the files `resume.json` doesn't list, those longer than
  listed, and a folder's; it keeps `pending.bin`, the `.565` files, the
  private files and the listed partials. With no `resume.json`, or a
  torn one, every partial goes; a name listed twice keeps nothing.
- A partial of 12,000,000 bytes whose `have` is 10,485,760 goes on from
  10,485,760 (`Range: bytes=10485760-`, `If-Range` its ETag); with no
  ETag, `If-Range` is the HTTP date of `modified` (1790000000123 ms is
  `Mon, 21 Sep 2026 14:13:20 GMT`); a 200, a changed `file-size` or
  `modified`: it starts over. So does an entry whose `have` is −5, past
  `size`, 10485760.0 or a string, or whose `etag` is a number.

**The play log** (2.20, 2.5.6; `vectors.json`'s `plays`, over the
goldens in `plays/` and `tags-0000002a.bin`):

- A play slot is 80 bytes, `4D 50 50 4C 01 01` then its fields, its CRC
  over bytes 0-75 at 76 (`plays.slot`: the golden's first play, its bytes
  and CRC 0xC2F1CF6F).
- Ids: deviceId `00:00:5e:00:53:01`, epoch 0x1122334455667788, seq 42 is
  `core2-00005e005301-1122334455667788-42`; epoch 1 keeps its zeros
  (`-0000000000000001-`); the longest, 46 characters, is
  `core2-fffffffffffe-ffffffffffffffff-4294967295`.
- Outcome 0 or 4 reads as stopped; source 4 as not said (`other`).
- The seq and bootSeq at boot (`plays.atBoot`) over the golden at its
  first sync (seven plays of EPOCH_1 in two boots): NVS at seq 0 and
  boot count 0 gives seq 8 and bootSeq 3, NVS at 9 and 5 gives 10 and 6,
  a new epoch 1 and 1. With seq 7's slot twice, different (a conflict a
  reader drops), the next seq is still 8. NVS put back at seq 3 and boot
  count 1 over the golden at its end (EPOCH_1's slots trimmed), with
  ACKS acknowledging EPOCH_1 to 7, gives seq 8 (ACKS's reservation:
  2.20.4) and bootSeq 2.
- The first sync's seven plays through `tags-0000002a.bin`: five sent
  (the first dated from the second, 185,000 ms of uptime later; a
  converted file's play goes to its row's `Music/Loose Intro.flac`), one
  the listener's file, one whose ledger stamp is invalid (sec2 31):
  neither sent; once the five are settled the mark is 7. At the end, a
  new epoch's plays 5-9 are sent and its plays 1-4 were dropped (a drop
  note of 4).
- One play of `Artist/Album/02 - Other.mp3`: a byte longer, not sent; an
  hour later, sent under a skew of +3,600 and not with none; a 0 stamp,
  not sent; no start and no dated play after it in its boot, not sent.
- On the card of several servers, a play of server 2 (peer 3 of the
  root's server) goes to server 0 with peerId 3; of server 3, to server
  1 with peerId 1.
- ACKS: deviceId `00:00:5e:00:53:01`, epoch 0x1122334455667788, seq 7
  is `00 00 5E 00 53 01 00 00 88 77 66 55 44 33 22 11 07 00 00 00 00 00
  00 00`. EPOCH_2 (0xF0E1D2C3B4A59687) sorts after EPOCH_1: unsigned. An
  ACKS whose CRC fails, out of order, or of 16-byte rows is ignored and
  the root reads; 32-byte rows read by their prefix.
- `history=1` lists major 1; `history=`, no key, or no file: none.

**Mood scores** (2.6.4, 3.4.3; `moods.json`, over the golden
`tags-moods.bin`):

- A value: 0.29 is 29, 0.57 is 57, 0.58 is 58 (a plain floor gives 28, 56
  and 57); 0.6999 is 69 and 0.7 is 70; 1.25 is 100 and −0.5 is 0; NULL is
  255.
- MOOD-FILTERS.md 5.7's track: the tail `03 3A 46 1D 31 FF 46 00`, the word
  0xB313; the filter 0x127 (Sad, Relaxed, Vocals and Danceable at
  Standard) holds.
- No row: 8 zero bytes, the word 0. A row of NULLs: `01 FF FF FF FF FF FF
  00`, the word 0xE400.
- `03 FF 46 1D 31 FF 46 00`, an order bit beside a 255, is a valid tail
  whose valence is NULL: the word 0xA313. 0xAB × 8 (`mptg-minor-1`'s) is
  no tail, nor is a tail with bit 0 clear, a bit of 3-7 set, byte 79 not
  0, or a value of 101-254.
- The filter words 0x800, 0x30 and 0x600 are invalid and read as 0: no
  filter. 0x200, a level alone, filters nothing.
- An album of 5 passing tracks of 9 analysed matches (10 > 9); 2 of 4
  doesn't; 0 of 0 doesn't. A track with no row isn't counted; a row of
  NULLs is.

**HASH_SAMPLED** (2.6.6): 26,214,399 bytes with hash-v 2 is a full MD5
(a download can be VERIFIED); 26,214,400 bytes with hash-v 2 is sampled;
30 MB with hash-v 1 is a full MD5.

**The root election** (2.5.4, 2.4.5):

- `manifest.bin` generation 5, `manifest.tmp` 6, both valid: the tmp.
- 5 and 5: the bin. If the two are one commit (the same commitId and
  headerCrc), readers use either and the software deletes neither before
  a disk check.
- The bin invalid, the tmp 6: the tmp.
- 6 and 5: the bin.
- No bin, a tmp of major 2: a v1 device has no transfer data; a v1
  software refuses to write.

**The builder's precedence** (2.9):

- The walk (s, t) and T (s, t): T.
- T (s, t − 3,600) under a skew of +3,600: T.
- T (s, t − 2), no skew: qfp; equal: T, and the confirmation is saved.
- T (s + 1, t) and a Scanned D record (s + 1, t): D.
- T UNREADABLE without FROM_API, and the device reads the tags: D.
- A Scanned D record of an older parserVersion, no T: path names, and
  the file goes Pending.
- The walk's `Acme/x.mp3` against T's `ACME/x.mp3`: no T match on the
  device.

**The software's matching** (2.10.2, 2.11, 2.8.5):

- The ledger has `ACME/Hits/01.mp3`; the card lists `Acme/Hits/01.mp3`
  with an equal size and time: unchanged, and the ledger takes the
  spelling `Acme/…`; no `01 (2).mp3`.
- A plan's write target that is on the card but not in the ledger is
  replaced in place.
- On macOS, a listed `Cafe` + U+0301 is recorded in NFC (`C3 A9`), hash
  F1B24FC757494F2B.

**The album folder** (2.14.1): `/music/Artist/Album/CD1/01.flac` takes
the thumbnail key of `/music/Artist/Album` (B1F7E69FBD466B59), not of
`/music/Artist/Album/CD1` (D9FA96D903A5A10C); `/music/Artist/x.mp3`
takes `/music/Artist` (4296E8541CC39B71).

**The extension** (2.8.3): an Opus stream the server stores as `x.ogg`
goes on the card as `x.opus`, its bytes unchanged, convertedTo 0.

**Card paths** (2.8.3-2.8.6; `vectors.json`'s `names`, the software's,
made by `tools/cardnames.py`: runs on a card, each with its layout,
`extensions`, what the card lists and the files named):

- The mark of `01 - Title.mp3` is that of `01 - Title`, the stem alone:
  ~DBDB.
- `Music/Artist/Album/` + 300 × `a` + `.mp3` goes on the card as
  `Artist/Album/` + 226 × `a` + `~7E21.mp3`, 255 bytes with `/music/`;
  with 100 × `€` instead, 75 of them are kept: 254 bytes, the cut at a
  code-point boundary. A folder of 200 × `B` over a stem of 200 × `c`:
  the tie goes to the file.
- A folder of 250 × `F` in `A` is cut to 177 × `F` + `~572D`, ending at
  byte 191, whichever of its files comes first: `x.mp3`, a 63-byte name
  (whole) or 100 × `t` + `.mp3` (cut itself, to 54 × `t` and its mark).
  A later run whose card lists that folder, with no ledger row, puts
  the album's next file there. A file of 80 × `u` + `.mp3` named first
  cuts it to 156 × `F`: only there is the folder still the longest name.
- A card folder of 247 × `G` leaves no room: its file is refused
  (`tooLong`).
- One run, on an empty card, naming `V/A/One.mp3` (id 7),
  `V/A/one.MP3` (id 3) and `W/a/ONE.mp3` (id 5): `A/one.MP3`,
  `A/ONE (2).mp3`, `A/One (3).mp3`. A card listing `Intro` as a file
  makes `V/Intro/x.mp3` `Intro (2)/x.mp3`; one listing the folder
  `Mine/Live.mp3` makes `V/Mine/Live.mp3` `Mine/Live (2).mp3`.
- Under the vpath layout, libraries `Music` of servers 0 and 1 on a
  card with the folder `music`: `music` (server 0's) and `Music (2)`; a
  vpath of 300 × `L` becomes the root 179 × `L` + `~D665`, ending at
  byte 191.

### 2.19 Sizes at 20,000 tracks (ESTIMATED)

| File | Size |
|---|---|
| `manifest.bin` | under 4 KB (SRVS: 40 bytes for each server besides the root's) |
| `tags-<g>.bin` | about 6.9 MB: RECS 1.44 MB, STRS about 2.4 MB (names about 31 B and runs about 87 B per track), HIDX 0.24 MB, ORIG 1.6 MB, OSTR about 1.2 MB. The device reads FOLD, RECS and STRS: about 3.9 MB, 2.3-3.3 s at 1.2-1.7 MB/s, during a build only. With mood tails (2.6.4) RECS is 1.6 MB, 0.16 MB more to read |
| `autodj-<g>.bin`, MPDJ v2 at k = 169 | about 10.6 MB (DJSL 10.24 MB; DJRF, DJPH and STRS 0.36 MB, the join's); one 512-byte slot read per pick (AUTODJ-INDEX.md 10.2) |
| `waves-<g>.bin`, MPWF v1 | 5.12 MB when every track has a slot (256 bytes a track); 4 or 5 slot reads a lookup, one lookup per track change (WAVEFORM-INDEX.md 6, 10) |
| `/.mstream/thumbs` | about 39 MB for 1,800 albums |
| `/.mstream/state.json`, `resume.json`, `run.lock` | a few KB; `resume/` holds the partials a parked run keeps, while they wait (2.12.8) |
| `/.player/tags.bin` | about 2.3 MB when the software covers every file (status rows, names); about 4.1 MB when the device scanned everything (HIDX, 0.24 MB, included) |
| `/.player/plays.jnl`, `plays.1.jnl` | at most 1,048,480 bytes together (2.20.2): 80 bytes a play, 13,106 plays, about 52 days at 250 plays a day |

All of it is small next to the music (about 700 MB per 100 tracks).

### 2.20 The play log: `/.player/plays.jnl` (MPPL v1)

#### 2.20.1 What it is

The device records every play of a card file in a log on the card. The
software reads it when the card is in a PC's reader, maps each play
through the ledger to its server's file, reports it to mStream
(`POST /api/v1/stats/plays`, part 4) and, in the next commit of a sync,
tells the device which plays it has (ACKS, 2.5.6). The log is the
device's (2.11): the software only reads it. `device.txt`'s `history`
says the firmware keeps one (2.15).

- **One format, fixed-size slots,** each with its own CRC: an append
  writes one slot, and a torn write loses only the slots it tore.
- **A play is (deviceId, epoch, seq):** the board's MAC, a random epoch
  that NVS keeps, a sequence number. The epoch is there because NVS gets
  erased (the firmware's own recovery; a flasher's install): without it,
  the seq would start again at 1, and mStream would take the new plays
  for repeats of plays it already has and drop them.
- **Nothing in it is believed on its word:** a play is sent only when
  its slot is whole, its file is still the ledger's (size and FAT time)
  and its start time is known.

#### 2.20.2 The files

- **`/.player/plays.jnl`** is the file the device appends to, and
  **`/.player/plays.1.jnl`** the one before it. A reader reads both, and
  `plays.<n>.jnl` for n from 2 to 9 (a later firmware's longer
  rotation), in any order: a play's place is its seq, not its file.
- A file is a sequence of 80-byte slots from offset 0, with no header.
  A trailing part shorter than a slot (a cut append) is ignored, and the
  device cuts it off before its next append, so it always appends at a
  slot boundary. A slot, once written, is never changed (the device MAY
  write a slot's same bytes over it, where it is, to finish an append
  whose sync the card failed: 2.20.5).
- **The cap:** a file holds at most 6,553 slots (524,240 bytes), the two
  together at most 1,048,480 bytes: the room the software keeps for the
  log when it fills a card. A device MAY use a smaller cap.
- **Rotation**, when the next slot would pass the cap:
  1. delete `plays.1.jnl` (or, while a twin shares its first cluster,
     rename it to a twin name: below), counting its valid play slots
     that the root's ACKS (2.5.6) doesn't acknowledge, and the `dropped`
     of each drop note in it that no acknowledged play follows (a note
     the software hasn't read: its count goes on);
  2. rename `plays.jnl` to `plays.1.jnl`;
  3. create `plays.jnl` and write a drop note first (2.20.3) when step 1
     counted any, then the play.

  A cut between steps 1 and 2 leaves `plays.jnl` alone, one between 2
  and 3 `plays.1.jnl` alone: the next append goes on either way (that
  rotation's drop note is lost: 2.20.5). A step the card fails with the
  device still running loses nothing of that: the slot is tried again
  (2.20.5) and the rotation with it, and step 1's count, once
  `plays.1.jnl` is gone, goes before whichever slot lands next. A
  `plays.1.jnl` the device can't read whole for step 1 (a sector gone
  bad) is left as it is while a later try may read it; a device MAY then
  go on with what it could read, the note counting that much, so the
  log isn't held back for good.
- **A cut inside step 2's rename** leaves both names on one cluster
  chain (2.12.1, "Cut renames"), and deleting either would free clusters
  the other still uses: 2.12.6's case, with `plays.jnl` as its tmp. So:
  - at each mount, before its first append, the device compares the two
    files' first clusters (`FIL.obj.sclust` after `f_open`); on equal
    ones it renames `plays.jnl` to a **twin name**, the first of
    `plays.xl1` to `plays.xl9` not on the card (a rename frees nothing),
    and the next play starts a new `plays.jnl`. The twin's slots are
    `plays.1.jnl`'s; the software doesn't read twin names;
  - while a twin shares `plays.1.jnl`'s first cluster, nothing deletes
    `plays.1.jnl`: the rotation's step 1 renames it to the next free twin
    name instead (its plays counted as the step says), and a trim leaves
    it;
  - a twin is deleted, at a mount, once no other file of the log
    (`plays.jnl`, `plays.1.jnl`, another twin) shares its first cluster,
    never before (a disk check on a PC copies cross-linked chains apart);
  - with all nine twin names taken, the device can't make the rename it
    needs and writes no slot until a disk check frees one: those plays
    are lost.
- **Trimming by ACKS.** The device MAY delete a log file (the file it
  appends to included: the next play starts a new one) when the root's
  ACKS acknowledges every valid play slot in it, it holds at least one,
  and a play slot comes after its last drop note (the software read each
  note with a play after it). Except by the rotation, it MUST NOT delete
  a file holding a play ACKS doesn't acknowledge, a drop note no play
  follows, or a slot it can't judge (a newer major's, or a valid slot of
  a kind it doesn't know: perhaps a later firmware's play). Neither the
  trim nor the rotation deletes a file a twin shares (above). A device
  that keeps listening stats (docs/LISTENING-STATS.md 5.5) trims a file
  only once its stats on the card hold its plays too: every play slot in
  it at or under the seq the stats' MARK keeps for its deviceId and
  epoch. Its rotation MAY save the stats first, so that step 1 deletes no
  play they don't hold; it never waits on that save, and when the save
  doesn't land those plays are lost to the stats
  (docs/LISTENING-STATS.md 5.5).

#### 2.20.3 The slot (80 bytes)

| Off | Size | Field | Meaning |
|---|---|---|---|
| 0 | 4 | magic | `MPPL` (the u32 0x4C50504D) |
| 4 | 1 | major | 1 |
| 5 | 1 | kind | 1 a play, 2 a drop note; any other: a later minor's (2.20.7) |
| 6 | 1 | outcome | a play's: 1 completed, 2 skipped, 3 stopped (below) |
| 7 | 1 | source | a play's: 0 not said, 1 manual, 2 shuffle, 3 autodj (below) |
| 8 | 4 | seq | a play's sequence number, from 1 (2.20.4) |
| 12 | 2 | pauseCount | a play's pauses, saturating at 65,535 |
| 14 | 1 | clock | 0 unset, 1 the RTC's time (valid at boot), 2 a host's (`@time`, this boot); informational: startedAt decides |
| 15 | 1 | reserved | 0 |
| 16 | 8 | epoch | the device's epoch (2.20.4) |
| 24 | 6 | deviceId | the device's id, 6 bytes (2.20.4) |
| 30 | 2 | reserved | 0 |
| 32 | 8 | startedAt | Unix ms (UTC) when the play began; 0 unknown, while the clock is unset |
| 40 | 4 | bootSeq | the device's boots in this epoch, from 1 (2.20.4) |
| 44 | 4 | uptimeMs | ms since that boot when the play began, mod 2^32 |
| 48 | 4 | playedMs | the audio played, pauses excluded; a drop note's: `dropped` |
| 52 | 4 | durationMs | the track's length as the device knew it; 0 unknown |
| 56 | 8 | pathHash | the played file's path hash (2.3.3) |
| 64 | 4 | size | its size |
| 68 | 4 | fatTime | its fatTime (2.3.4) |
| 72 | 4 | generation | the generation of the root that counted when the play began (2.5.4); 0 none |
| 76 | 4 | crc | CRC-32 (2.3.2) of bytes [0, 76) |

- **A drop note** (kind 2) says the rotation removed `dropped` play
  slots that ACKS didn't acknowledge, the unread drop notes it removed
  counted in (2.20.2, step 1; saturating at 2^32 − 1): plays lost before
  any software read them. It is written just before the play whose
  append caused the rotation, with that play's clock, epoch, deviceId,
  startedAt, bootSeq and uptimeMs; its outcome, source, seq, pauseCount
  and bytes 52-75 are 0.
- **outcome:** 1 **completed**, played to its end; 2 **skipped**, the
  listener went to another track (next, previous, a pick) before its
  end; 3 **stopped**, playback ended any other way (stop, a power-off or
  restart, the card pulled, the sleep timer).
- **source:** 1 **manual**, the queue as the listener built it; 2
  **shuffle**, the queue shuffled; 3 **autodj**, a track Auto DJ added;
  0 not said. Plays from a playlist on the player (firmware with the
  playlists' step 2a, 2026-12-08) are queue plays, their source the
  queue's as for any other: shuffle while the queue is shuffled (the
  playlist's Shuffle turns that on), else manual. There is no playlist
  source: one would be a change to this contract.

| Field | An unknown value reads as |
|---|---|
| `kind` (3-255) | a later minor's slot: skipped, counted |
| `outcome` (0, or above 3) | 3, stopped |
| `source` (above 3) | 0, not said |
| `clock` (above 2) | not said: startedAt decides |

#### 2.20.4 The device's ids, the seq, the play's id

- **deviceId** is the ESP32's base MAC from eFuse, its 6 bytes in their
  printed order (`esp_efuse_mac_get_default`); never all zeros.
- **epoch** is a random u64 other than 0, from the hardware RNG, made
  whenever NVS holds none: the first boot, the firmware's NVS recovery
  (`nvs_flash_erase`), a flasher's erase (an install over another
  firmware, or a chosen erase). NVS keeps it with the seq and the boot
  count.
- **seq** counts the play slots of one deviceId and epoch, from 1; no
  seq is used twice. The device stores a seq in NVS before it appends the
  slot that uses it (it MAY reserve several at once; the unused ones are
  skipped, and a reader takes no gap for a loss). **At boot:** the next
  seq is max(NVS's seq, the highest seq of a valid play slot of this
  deviceId and epoch in the mounted card's log, the seq the root's ACKS
  (2.5.6) acknowledges for them, and, on a device that keeps listening
  stats, the highest seq its stats hold for them: their MARK,
  docs/LISTENING-STATS.md 5.6) + 1. ACKS's and MARK's are reservations,
  as the sentence above allows: with NVS put back from a backup behind a
  log the device already trimmed, a new play would otherwise reuse a seq
  ACKS acknowledges: read as sent, it would never be sent.
  (0.14.0 takes NVS's and the log's alone; ACKS's and MARK's come with
  the stats' firmware, docs/LISTENING-STATS.md S1.) Every valid slot of
  the log's files (2.20.2's names) counts: both of a byte-equal pair,
  which a reader takes once, and both slots of a conflict, which a reader
  drops (2.20.6, item 3), since that seq was used. The twin names
  (`plays.xl1` to `plays.xl9`) needn't be read: a twin holds the slots of
  a `plays.1.jnl`, whose chain it still shares (read under that name), or
  which it was until a rotation renamed it and moved `plays.jnl`, with
  every later slot, to `plays.1.jnl`. So no twin holds a seq or a bootSeq
  above those the log's files hold, or held before a trim. A seq that
  would pass 2^32 − 1 takes a new epoch.
- **bootSeq** counts the device's boots in one epoch, from 1; NVS keeps
  the count, stored at boot before any slot uses it. **At boot:** this
  boot's bootSeq is max(NVS's boot count, the highest bootSeq of a valid
  slot, a play or a drop note, of this deviceId and epoch in the mounted
  card's log) + 1. NVS behind the card for the seq is behind for the
  boot count too, and two boots with one bootSeq would date a play from
  another boot's (2.20.6, item 7).
- **bootSeq and uptimeMs** place a play inside one boot: they date a
  play made before the clock was set (2.20.6).
- **The play's id**, mStream's idempotency key, is `core2-`, deviceId as
  12 lowercase hex digits, `-`, epoch as 16 lowercase hex digits (most
  significant first), `-`, seq in decimal without leading zeros: at most
  46 characters, under mStream's 128 (`src/api/stats.js`). deviceId
  `00:00:5e:00:53:01`, epoch 0x1122334455667788, seq 42:
  `core2-00005e005301-1122334455667788-42`. mStream answers an id it
  already has as a duplicate and an id another user sent as invalid: the
  MAC and the random epoch make the ids the board's own. The MAC goes
  only to the listener's own server.

#### 2.20.5 Writing (the device)

- **Which plays:** one slot for each play of a card file under `/music`:
  a track the player started, from its beginning or a resume point,
  until it ended or another took its place. A repeat is a new play; the
  built-in tracks aren't logged. The device MAY leave out plays of under
  1 s of audio.
- **When:** at the play's end, one append and an `f_sync`, kept out of
  the gapless window. The open play is ended (stopped) and written at
  every orderly power-off or restart: the idle power-off, the CPU
  speed's restart and the card guard's.
- **A slot the card fails** (a write, a sync, a rename, a question of
  the log's files; the card pulled) MAY be tried again, and is then the
  same slot: the seq taken for it and the bytes first encoded, whatever
  the clock says by then, so no play is two slots that differ and no seq
  is used twice (2.20.4). A try whose write had landed, only its sync or
  its close failing, is the log's last slot: the device writes those
  bytes over themselves and syncs, and the play is one slot. (Were both
  to land they are byte-equal: one play to a reader, 2.20.6 item 3.) The
  device writes no later play before it, so the log's order is the
  plays'; a play it gives up on is lost, its seq never on the card.
- **The fields:** startedAt is the wall time the play began, the clock
  at the slot's write less the uptime since it began, so a clock set
  during the play still dates it; 0 (clock 0) while the clock is unset.
  playedMs counts the audio played, pauses excluded (after a seek, the
  time played, not the position). pathHash, size and fatTime are the
  file as the device's library has it: its names as FatFs gives them,
  the raw FAT fields, as the walk reads them (2.10.1).
- **What a cut loses.** A cut during an append can tear the sectors being
  written (on an SD card perhaps a little more, the card's own pages):
  the slots in them fail their CRC, and those plays are lost, never one
  credited wrongly. A hard power-off or a flat battery loses the open
  play. Every other slot was synced. A cut between a rotation's steps
  (2.20.2) also loses that rotation's drop note: step 1's count is held
  in memory only, and the next rotation finds nothing left to count. The
  plays it counted were going either way, and no slot written is lost.

#### 2.20.6 Reading (the software)

1. **The slots.** The software reads the files of 2.20.2 and never
   writes, renames or deletes them. A slot is **valid** when its magic is
   `MPPL`, its major 1 and its CRC good. One whose magic is `MPPL` and
   major another is a newer firmware's: skipped and counted (the
   software needs an update). Any other invalid slot is damaged: skipped
   and counted, and reading goes on with the next one. A valid slot of
   an unknown kind is skipped. A file longer than the cap (2.20.2) holds
   bytes no device wrote: a reader MAY read only its first 524,240 bytes,
   counting what it leaves as damaged slots, one for each 80 bytes or
   part of them.
2. **A play slot is used** when its epoch isn't 0, its seq is at least 1
   and its deviceId isn't all zeros.
3. **Each play once.** Slots with one (deviceId, epoch, seq) that are
   byte-equal (a cut rotation's twins) are one play. Slots with one key
   and different bytes are both dropped and counted: a play is never
   credited wrongly. Byte-equal drop notes count once.
4. **The new plays** are those above the posted mark of their (deviceId,
   epoch) in `state.json` (2.12.7).
5. **When.** At step 5 of a run (2.12.1), once the card is listed (T's
   skew and its spellings come from the listing), before the run plans,
   and before a checkpoint deletes the tags file the plays map through
   (step 9): the software maps each new play and keeps the result in its
   own store (the terminal's play outbox). A post that fails blocks
   nothing and loses nothing. A look that only reads (a status) maps them
   the same way.
6. **Its file.** T of the root that counts (2.5.4) has the record whose
   path hash is the slot's pathHash (HIDX, 2.6.7; two records with that
   hash: none), with the slot's size, and a fatTime equal to the slot's or
   differing from it by T's skew (2.3.4), both stamps valid: a 0 or an
   invalid stamp never matches, since a slot has no qfp. The software MAY
   also take the path hashes of this run's listing, where 2.10.2 matched
   a listed file to a ledger row under another spelling. The play is of
   that row's serverPath on that row's server (2.5.5). A row renamed on
   the server since MAY be mapped to its new path by the row's audioHash
   in the server's manifest.
7. **Its start.** A startedAt other than 0 is the play's start. A play
   with 0 takes it from the first play after it, by seq, of the same
   deviceId, epoch and bootSeq that has one (2.20.4's boot rule keeps
   two boots of an epoch apart): that play's startedAt less ((its
   uptimeMs − this one's uptimeMs) mod 2^32). With none, the start is
   unknown, and the play isn't sent (item 8).
8. **Not sent, counted:** a play with no row (the listener's own file),
   one whose file isn't the row's (its size or time differ), one with no
   start (played before the clock was ever set), one mStream's schema
   refuses (a serverPath over 2,048 characters; a start, a played time
   or a length above 2^53 − 1: one such play fails the whole call it
   rides in), and every play of a card made for someone else (item 11).
   The software shows how many, and the drop notes' sum: plays lost
   before it read them.
9. **Where it goes:** only to the server that 2.11's test says is the
   row's own; a peer's play goes to its parent, with the peer's id and a
   track snapshot (mStream's federated plays). A play for a server the
   software doesn't reach now waits in its store. A play that waits
   there stays until its server has answered it, whatever the posted
   mark says by then (the device's rotation dropped its slot, or
   another computer's run settled it): it goes when its server is next
   read, which answers a play it already has as a duplicate. Only a run
   that reads another server drops a waiting play the mark has passed.
10. **The posted mark** of each (deviceId, epoch) rises to the highest
    seq up to which every play on the card is settled (the server
    answered it: accepted, a duplicate, or rejected, but for the two
    rejections of item 12) or isn't sent (item 8). A play still waiting
    holds it back; a seq the card doesn't hold (lost, or reserved and
    never used) doesn't. The next commit's ACKS follow the marks
    (2.5.6). A look that sends the plays without a sync writes nothing
    to the card: what it settled stays in the software's store until a
    sync stores the marks.
11. **A card made for someone else** (the software's setting, in
    `state.json`: 2.12.7) sends none of its plays, then or later. Each
    new play is counted and settled as it is, with a ledger or without:
    it is never mapped, and the mark passes it. The card's **gift
    ranges**, in `state.json` beside the marks, take it in: of each
    (deviceId, epoch), the seqs from the first play counted so to the
    last, split where a play of the log between them wasn't (one the
    software had mapped before the card was marked); a range that
    touches or overlaps another of its (deviceId, epoch) joins it. Marks
    and ranges are written by the one write that settles those plays
    (the state file of a sync of such a card; the write that makes it
    the listener's own again), never before it, and the software keeps
    nothing of them in its own store: a run that stops before that write
    leaves them as new as it found them. The commits of the run that
    first counts a play so don't acknowledge it (they come before the
    state file); the next commit's ACKS do, and let the device trim it.
    - Every look, by any software and whatever the setting says by then,
      counts a new play in a gift range as such a card's: never mapped,
      never sent, the mark passing it. A state file with no ranges (an
      older one) has none. The ranges are read whatever card id the
      state file names, as the setting is.
    - The plays the log holds when the setting changes, either way, are
      such a card's too, since nothing tells when a play was made. A
      card just marked has them settled at its next sync. One made the
      listener's own again has them settled in the write that changes
      the setting (the marks and the ranges, in `state.json`), and keeps
      the setting when the software can't read the log.
    - The plays the software had mapped before the card was marked wait
      in its store, hold the mark at the first of them, and go once the
      card is the listener's own again. No gift range holds them: they
      lie below the range of the time the card was marked, or between
      two ranges. Another software, or the same one with its store lost,
      maps them as the listener's own plays.
12. **A rejection that may pass** doesn't settle its play, which waits
    in the store and holds its mark:
    - `unknown-track`, mStream's answer for a file its scan hasn't
      reached as for one it no longer has. It settles the play only
      when the run read the server's whole listing (the manifest of
      part 4), no page of it saying a scan was running and its revision
      the same on every page, and that listing covers the play's library
      and lacks its path: the file is gone from the server. With no
      listing read (a 304), one that holds the path, or one of other
      libraries, the play waits. While a listing read during a scan
      lacks its path, the play isn't sent at all;
    - `bad-time`, when the software's own clock finds the start no more
      than 5 minutes ahead: the server's clock is the one that is off.
      A start further ahead (the player's clock was wrong) settles;
    - either for 30 days from the play's start at most, by the
      software's clock: past that the server's answer settles the play,
      whatever its reason.
    - a start more than 5 minutes ahead of the software's clock gives
      no day to count those 30 from: such a play waits 30 days from
      when the software first held it (a time it keeps with the play in
      its store), so a software whose own clock runs slow doesn't settle
      a fresh play. A `bad-time` answer for such a start settles it at
      once, as above.

**The post** (proposed, the software's; mStream's
`POST /api/v1/stats/plays` takes up to 200 plays a call):

| From the play | mStream |
|---|---|
| its id (2.20.4) | `id` |
| the row's serverPath | `filePath` |
| its start | `startedAt`, epoch ms |
| playedMs, pauseCount | `playedMs`, `pauseCount` |
| durationMs, when not 0 | `durationMs` |
| outcome | `outcome`: `completed`, `skipped`, `stopped` |
| source | `source`: `manual`, `shuffle`, `autodj`; not said: `device`, or `other` to an mStream older than that source |
| the card | `client`: `name` `mstream-core2`, `version` the firmware in `device.txt`, `instanceId` the cardId as 16 lowercase hex digits |
| a peer's row | posted to its parent, with `peerId` and `track` (title, artist and album from T's record; durationMs) |

mStream decides what counts as a play (30 s, or half the track), and
takes a startedAt at most 5 minutes ahead of its clock and within its
retention (24 months by default): an older play comes back rejected
(`bad-time`), and so does one ahead of its clock; a play whose path it
has no track for comes back rejected too (`unknown-track`). Item 12
says which of those settle a play.

**A call mStream refuses whole** (a 400: its validator refuses every
play of a call for one play's field). The plays the software knows it
refuses are never sent (item 8). For the rest:
- a call refused goes again one play at a time, each with the source
  it had. A play with a `device` source refused alone goes once more
  with `other` in its place: an mStream older than that source refuses
  a call for it whole. Taken so, the plays after it go with `other` too.
  A play refused alone (with `other` too, for a `device` one) is the one
  at fault, and settles as a play not sent does, once the server has
  taken another call of the same post. With no call taken the fault may
  be the request's (the `client` block, a schema the software doesn't
  know): nothing settles on it, and each play waits, 30 days from its
  start at most, as item 12's do.

#### 2.20.7 Versions

- **The slot's major** is 1. A reader skips a slot of another major and
  counts it; a writer writes the one it knows. `device.txt`'s `history`
  lists the majors the firmware writes (2.15).
- **A minor** adds kinds, which older readers skip; fields in the
  reserved bytes (byte 15, bytes 30-31), where zero means absent; enum
  values, as 2.20.3's table says. The slot stays 80 bytes in major 1: a
  longer slot, or a field given another meaning, is a new major.
- 2.4.5's rule that a minor's fields be re-derivable is for files a
  writer carries forward. Nobody rewrites a play slot: a field a minor
  adds is simply zero in the slots of a firmware older than it.

### 2.21 Waveforms: `waves-<gen>.bin` (MPWF v1)

- An optional companion of a commit, like 2.13's: for each card file the
  software has the server's peaks for, its length and its shape, 240 bars in
  a 256-byte slot, the slots sorted by path hash. The device reads the slot
  of the track Now Playing shows. A track without one shows the plain line.
- **Its format is specified apart, in docs/WAVEFORM-INDEX.md** (MPWF major
  1, 2026-11-01): the header and the section, the bars, the lookup, when to
  write a file, the reader's checks, the sizes, the device's notes
  (informative) and the test vectors. Both sides follow it; this section
  keeps only what ties the file to the rest of the contract.
- **The root** names the file in COMP with a key of zeros (2.5.3); a bad
  entry costs only itself. The file is valid only when the root names it and
  it validates, its generation, fileBytes and headerCrc the entry's. When to
  write a new file, and when to name the old one again, is WAVEFORM-INDEX.md
  7.3. The software writes MPWF v1 only when `device.txt`'s `read.mpwf`
  lists 1 (2.15) and it has a row to write; otherwise the root names no MPWF.
- **Everything in it can be derived again** (2.4.5), and it holds no memory
  of what was asked and no content hash: a track the server has no peaks for
  has no slot, a later run may ask again, and a kept slot is matched through
  the old root's ledger (2.6.6; WAVEFORM-INDEX.md 7.3).
- **A fetch that stops short is no failed run,** unlike AutoDJ's no vectors,
  no index: the software keeps what came, with the old rows that still hold,
  and never deletes the old file while it names useful rows. Only with no row
  left is there no file, as with AutoDJ's. No commit is made for the waves
  alone unless the bytes change (2.5.6's reason: the device builds its library
  again).

---

## 3. The device side: boot, scanner, builder, budgets

The player's half. It reads part 2's files and never writes `/.mstream/`;
everything it keeps is in `/.player/`. Figures carry the research's
labels; device times are to be measured in milestones L0-L5 (part 6).

### 3.1 What changes, in short

- **Boot stops walking the card.** `Library::begin()` loads
  `/.player/library.idx` when its inputs still match, and the card is
  checked by a background walk after the UI is up. After a transfer, the
  boot builds from T without walking. Only a card with no records at all
  (a card-reader fill, or the first boot of this firmware) walks at boot.
- **The walk lists once, with sizes and FAT times**, through FatFs's
  `f_readdir` (`FILINFO` carries both), one folder at a time, and skips
  folders whose digest is unchanged.
- **A PSRAM sector cache under FatFs** (128 KB: 3.2.7) makes the walk and every
  open fast on a big card. It is the precondition for 20,000 tracks.
- **The scanner reads only files no fresh record covers**: on a
  transfer-filled card, none. It shares one card worker with the
  thumbnails, runs on battery and while playing, and yields to covers,
  scrolling, track changes and a low PCM ring. A journal makes it
  resumable after any power-off.
- **One update step** rebuilds the index for every caller: it frees the
  old index first (two don't fit at 20k), and the queue follows through
  `queue.txt` instead of an in-PSRAM text copy.
- **Stage A** shows tag names on folder albums (part 5).

### 3.2 Boot

#### 3.2.1 Today (READ)

- `Library::begin()` runs in `setup()` before the UI (`src/main.cpp`).
- **Every boot** walks `/music` to hash the paths (`signatureWalk`;
  FNV-1a 64 over the paths only, `src/app/Library.cpp`). **A changed card**
  walks a second time to build.
- The walk is POSIX `opendir`/`readdir` by full path
  (`LocalStorage::forEachFile`). FatFs resolves every open from the root
  (`FF_FS_RPATH 0`), and the SD driver caches nothing and takes the SPI
  bus once per single-sector read (`sd_diskio.cpp`).
- At the user's shape (705 entries in `/music`, about 56 directory sectors
  per open), the walk costs **89-148 s at 20k** (ESTIMATED, calibrated at
  0.6-1.0 ms per sector on the device's own card; metascan section 5.3).
  On today's 77-track card it is 52-71 ms (MEASURED).

#### 3.2.2 The new boot

1. **Read the root:** `/.mstream/manifest.bin` and `manifest.tmp` (2.5.4),
   then the named MPTG companion's header and directory: three small
   reads, a few ms. Result: (cardId, generation, commitId, T's headerCrc),
   or no transfer data, or **unread**: the card failed a read of a root or of T
   (a read, the volume's lock, no memory for the file) at each of four tries
   (`cardroot::readAtBoot()`: 1.4 s of waits between them, and about 10 s more
   against a card that has stopped answering, ESTIMATED from the SD driver's
   delays). That says nothing of the transfer, and isn't damage. A file whose own
   directory entry or FAT chain is damaged (FatFs's FR_INT_ERR) is none of this:
   the card answered, no read again changes it, and the file is invalid.
2. **Read D (`TagStore::open()`) and `library.idx`'s header:** D's frame and its
   journals; the index's version, the rules version, the **hard inputs** (the
   transfer's identity above) and the **soft inputs** (D's headerCrc and its
   journal's sequence). Each of the two, like the root, says what is there, or that
   it isn't, or that it is damaged, or **unread**: the card failed a read of it (the
   same read, volume's lock or no memory for the file), or of the way to it, and
   nothing is known of it (`TagStore::readFailed()`, `Saved::Unread`). `readAtBoot()`'s
   waits apply to the first that meets a fault: a card still failing after them won't be
   back for the next reader, which reads once.
3. **Decide:**

| `library.idx` | Records on the card | At boot | Then, in the background |
|---|---|---|---|
| v7, hard inputs match, and the build-at-boot marker `/.player/build.req` present (a build was deferred: 3.4.2) | any | Compact the journals if any. **Build from the records** behind the boot screen, on a fresh heap, as in the next row; the marker goes after the save. Out of PSRAM even here: **load it** as the next row does (stale, but a library), the marker goes, and that session's short memory checks don't write it again (as built: 3.9). | The validation walk (3.2.3). |
| v7, hard inputs match, no marker | any | **Load it:** 1.8 MB, 1.1-1.5 s at 20k (ESTIMATED; 1,504 ms at 19,413 tracks with no mood words, MEASURED 2026-11-06, 3.5). No walk. | The validation walk (3.2.3). If the soft inputs differ (the scan went on after the last build), resume the scan; rebuild at its end. |
| v7, the transfer's identity differs (a transfer happened, or `/.mstream` is gone or damaged) | T valid, or D only | Compact the journals if any (0-3 s). **Build from T (if valid) and D** behind the boot screen, a new T's listing standing in for the walk (2.9): about 7-9 s at 20k (ESTIMATED from UI-SPIKE's measured rates: 3.5-5 s of reads, 2.2-2.6 s of adds, about 1.3 s to finish), then the save. Without T, D's rows for files T covered turn Pending. | The walk confirms; files it finds changed go Pending; the scan reads the Pending files. |
| v7, built from a transfer (its identity isn't zeros), the root **unread**, whatever the marker | any | **Load it.** Nothing is built over it: taken for no transfer, the read would build from D alone, every file T lists under its path, and the scan would set out on them all. A marker stays. | None: no walk, no scan and no update step this session (`Decision::holdJobs`, `CardTasks::begin()`). The next boot asks again: a fault that lasts holds every boot, until a disk check or a PC mends or removes the file. Covers, Auto DJ and the waveform bar go on, the last two reading the root again (`docs/AUTODJ.md` 6.6, `docs/WAVEFORM-INDEX.md` 11). |
| v7, whatever its identity | D or its journals **unread** | **Load it.** Nothing is built, whatever the marker: the marker stays. | None, as the row above: `Decision::holdJobs`. Taken for no D, the walk and the scan would start the records over, and their compaction replace them. |
| v1-v6, missing or corrupt | D or its journals **unread** | **`/music` walked for this session**, by its paths, nothing saved: a build without D leaves out every file T doesn't list. | None. |
| **Unread** | D there and read, listing the card (T in use, or walked), and the root read | The journals compacted if any, then **built from the records for this session alone**: nothing saved, `library.idx` as it is, a marker kept. It stands only as the whole library: T or D left out, or journals left, and `/music` is walked instead. | None. |
| **Unread** | Anything else (no D, D not listing the card, the root unread) | **`/music` walked for this session**, nothing saved. | None. |
| an older rules version, v1-v6 (0.12.0's is v6), missing or corrupt | some | Build from the records. No walk. (A read the card fails in that build: `/music` walked for the session, below.) | The walk. |
| v1-v6, missing or corrupt | none: a card-reader card, or this firmware's first boot on a 0.7 card | **Walk now**, with a progress line, into a path-named index and a D of all-Pending entries: about 9-11 s of walk at 20k with the sector cache (89-148 s without), plus about 3.5-4 s to build; about 70 ms on today's card. | The scan (3.3). |
| any | NoMemory | As today: no library; the built-in tracks still play. | none |

Any other library takes these rows with the root unread, as a card with no
transfer data. One with no transfer in it (its identity zeros) matches, and one the
boot can't load is built or walked, its jobs running: none has a transfer's library
to lose. What they save has no identity, so the first boot that reads a root builds
from it. Auto DJ and the waveform bar stay without their files until a remount or
that boot (Auto DJ by `Dc` too), and don't read the root on a timer as they do in a
held session: on a card silent past its init such a read makes FatFs's next call a remount,
and one with a job under way restarts the player (3.8), twice a power-on (`docs/AUTODJ.md` 6.6).

**A read the card fails is never a file that's missing or damaged** (2026-11-02). Taken
for one, on a card in the shape it is on (MEASURED on the host, the firmware's own
`Library`, `CardTasks`, `QueueStore` and FatFs over a modelled SD driver, one boot's fault,
the sector back before the session goes on; counts per the 6 tracks of that card, whose
queue held them all):

| Sector failing, for `Library::begin()` alone | Then | After the session |
|---|---|---|
| `library.idx` | Built from T and D, and saved | The same bytes: a slow boot, no more |
| `tags.bin` | Loaded; the walk starts D over | D replaced; every file T doesn't list read again (2 of 6 with T, 6 of 6 without, 0 of 6 all from T). 3-6 min at 20k with no T (ESTIMATED, 3.3.4) |
| `/.player`'s directory (D and `library.idx` together) | With T: T alone, 4 of 6 | **`queue.txt` cut from 6 lines to 4, for good**; D replaced |
| `/.player`'s and `/music`'s directories, no T | Walked: 0 tracks | **`queue.txt` cut from 6 lines to 0, for good**; D replaced |

So the worst cost far more than a slow boot. The queue's restore dropped what the library
didn't list and wrote the file again (no more: **The queue's file**, below), and a partial
library was taken for one that knows. Hence these rows' rule: **what such a boot shows is `library.idx`, or the same
library built for the session, or `/music` walked for the session: never a part of one
from the records**, and it writes no library and holds the card jobs. A boot that holds its
jobs sets up no default queue (`main.cpp`). The queue's own two rules are below (**The queue's
file**): no boot sets one up over a `queue.txt` it couldn't read.

- **The session's walk** is the last of what such a boot can show: every track by its path,
  no tags, none of it saved, so the next boot asks again. It costs what a walk at boot does
  (16-18 s at 19,412 tracks, MEASURED on the device below). Its listing can't be told whole on a
  card in trouble (the VFS's can't tell a folder that failed to read from an empty one, or
  FatFs's FR_INT_ERR from a fault), so tracks it doesn't list aren't known to be gone: the
  queue's restore keeps them in the file (`QueueSaver::keptFile()`, `Booted::sessionWalked()`,
  `Library::listsCard()`), for the next boot. Meanwhile an edit of the queue, the listener's or
  Auto DJ's, replaces the file, as it does after a boot with no library. No PSRAM for the
  walk, or a card that gives it nothing: no library, as today, or none of its tracks.
- **A build's own reads:** a read of T or D the card fails as a boot's build reads them (an
  open too; the compaction before it, and that compaction's reload of the new D) ends the
  build: nothing saved, a marker kept, the card jobs held. A `library.idx` that says it is a
  library (Matches or Differs) comes back (`Booted::keptSaved`); else the session's walk,
  whatever row the build came from. T or D that fail on their own records or checks are the
  files' fault: built around and saved, as records left out. The session's build alone takes
  neither: it stands in for a library that lists the card, so T or D left out means the walk.
- **The rule's reads** (`settle()`, 2.12.6): a question of the card that fails stops it
  (`Settle::Unread`, nothing more done): "no X" or "nothing shares this chain" may be only
  that read. `prepareTmp()` and `replace()` refuse likewise. A whole `tags.tmp` or
  `library.tmp` alone keeps through a check the card fails (`Settle::Kept`), and through a
  rename that fails; and `tags.tmp` kept for any reason, no memory for its check too, reads
  as D unread (`TagStore::tmpKept()`): the jobs on no D would be the same harm.
- **A compaction's reads of D** (3.3.2) fail it, D and the journals as they are, unless
  they fail on D's own records (below). Before, one read left D out, and the walk and the
  scan began again; its journals alone replaced it. The update step after such a compaction
  ends before its fence (`TagStore::compactionUnread()`): its build would read the same D,
  behind the fence, for nothing. And no chunk, walk, compaction or update step
  goes through on records that are unread (`readFailed()`, a compaction's reload too).
- **What is the file's fault:** one whose own directory entry or FAT chain is damaged
  (FatFs's FR_INT_ERR, `File::damaged()`), cut, or failing its checks, as for the root. The
  card answered, no read again changes it: D is absent, `library.idx` corrupt, and the rows
  above that say so apply.
- **Costs left as they are:** a fault that lasts holds every boot, until a disk check or a
  PC mends or removes the file. On `library.idx` that is the session's build at each boot
  (12-17 s more at 19,412 tracks, MEASURED, the failed reads' own time and up to 1.4 s of waits in it) and no walk, scan or update
  step, where before the first boot's save healed it. Removing the file on a PC ends it; so
  does a card that comes back. A boot with no library, or a session's walk that doesn't list the
  current track, clears the queue's resume point: the queue and its
  position come back, the second within the track doesn't. And a
  read of T or D that fails as a boot's build reads them, with no `library.idx` to load, costs the
  session its tags even when the build would have listed every track: a build that lost
  tracks looks the same from here. A build is read again once after such a read, 100 ms on, so
  a one-off costs neither the session's jobs nor a new library (not where the boot's waits
  no longer apply); no more, as it is long, and the session goes on from `library.idx` or the
  walk, and the next boot asks again.
- **The journals' own fault that lasts:** `tags.jnl` or `walk.jnl` failing all four of the boot's
  opens, with `tags.bin` read. The last open takes them as far as they read, as a torn tail
  (`TagStore::Opened::journalsUnread`), and the jobs run: the scan reads those files again, the
  walk walks, and the next chunk or compaction replaces the file. Held, the jobs would stop at
  every boot over files the card can give again, until a PC removed one. The cost is the scan's
  work past that read. A boot whose waits no longer apply (the root failed first), and the
  guard's open after a remount, hold as for D. FatFs's create takes back the file's own clusters,
  so a new journal goes over the sector that failed: that heals on a card that remaps a sector
  it is told to write, as flash does. On the rig, whose bad sector stays bad through a write it
  took, the same reads fail at every boot: 0 restarts, D and the library as they were, the same
  scan again.
- **The queue's file** (`lib/core/QueueFile`, 2026-11-03). Nothing rebuilds `queue.txt`, so:
  - **A read the card fails is no queue that's gone.** `QueueStore::restore()` reads through
    FatFs on the card, whose answer the VFS doesn't pass on, and asks again after
    `tagstore::kBootWaitsMs`, unless an earlier reader of this boot spent them
    (`Library::bootReadsFailed()`). A whole `queue.tmp` stands in as ever. Each read failed
    (`Restore::Unread`): the queue is empty for the session, no default queue, nothing
    written, the file's NVS position and resume point left for the next boot, and Now Playing and
    the Queue tab say so (`library_row_rescan_unread`). The file isn't asked again this session
    (on a card silent past its init, such a read at the update step is a remount under a job: a restart).
    Only the first write of a queue with something in it goes over it (`QueueStore::keepUnread()`: a
    shuffle toggled, an add undone before its write, are nothing the listener chose instead). A read
    that fails in the last line counts the same (`ByteSource::failed()`): what came before it reads
    as that line, and the count holds, so it would have dropped that line for good, at the update
    step's read back too, which goes through FatFs now. That read back goes again at once if it fails
    (no waits: the loop is held), and if that fails the session is in the same state as the boot's:
    the queue empty, what plays stopped, and the file with its line and resume point for the next boot.
    A file that is missing, cut, or whose own directory entry or chain is damaged (`FR_INT_ERR`,
    `File::damaged()`) is the file's word, as for the root: the default queue.
  - **A line leaves the file only when the card says its file is gone.** A library can leave
    files out with no fault known: `/music` walked through a VFS that can't tell a folder that
    failed to read from an empty one, or T alone with D absent or failing its checks, and the
    next boot loads the same library. So its word isn't enough, at any boot. A line it doesn't
    list goes into the queue by its path (`TrackCatalog::Unlisted`, an id of its own). Then,
    with the file closed (on a card silent past its init, a question makes FatFs's next call a remount,
    which an open file doesn't survive), `queuefile::Lookup` asks `Fs::look()`, FatFs's `f_stat`:
    `FR_NO_FILE`, `FR_NO_PATH`, a name it can't write or a folder at that path say it's gone,
    and the file is read once more to leave those lines out, and written again as ever. Anything
    else is no such word: the line stays, and the first such answer ends the questions for that
    read (at most about 0.6 s of a card that has stopped answering; `FR_INT_ERR` too: a disk
    check may bring the file back). Questions stop after 5 s at the boot and 0.5 s at the
    update step's read back, the lines left staying by their paths. A library that lists every
    line asks nothing.
  - **Why by path and not by keeping the file aside** (`QueueSaver::keptFile()`, which a first
    version of this used for any library that might leave files out, and which still serves
    no library at all and the session's walk). The file stays the queue, so what broke then
    doesn't arise. It held for one boot, because the library is saved and the next boot loads it
    as whole: the question is asked at each read now. Playback jumped at the next update step,
    because `QueueRemap` returned to the file's line and `currentMoved()` started another track:
    the file's lines are the queue's positions now, and the current line is the one that plays.
    Position and resume were lost, in sessions with no fault too: they are saved as for any queue,
    a resume point on a line by its path included. An Auto DJ pick or an edit overwrote the kept
    file: those lines are entries, and go out with it. An update step that lists them gives them
    library ids; one that doesn't asks again.
  - **No memory to read it is no word on it either** (2026-11-05). No PSRAM for the read's own
    blocks (the ids, and shuffled the ranks, 4 bytes a line each) or for the queue's
    (`QueueModel::assign()`) read as "not a whole queue file", and the boot's default queue went
    over a whole one. It is unread now (`Restored::noMemory`), as no PSRAM for the file's FIL
    already was (`FR_NOT_ENOUGH_CORE`): read again after the boot's waits, a whole `queue.tmp`
    standing in, then the queue empty for the session and nothing written. The log says `no PSRAM
    for its read`; Now Playing and the Queue tab say what they say for a read the card fails. A
    header that claims more lines than memory holds is the same: the read can't tell its file
    from a whole one.
  - **Only a whole `queue.tmp` replaces the file, and a whole one is kept** (2026-11-05; 3.8's save
    check, taken further). The write goes through the VFS, whose close writes the last of it (newlib's
    4 KB buffer, all of a queue of about 60 lines of 70-byte paths; FatFs's last sector; the file's
    directory entry) and says nothing: a card that refused those writes, or stopped answering, left
    `queue.tmp` cut or empty, and the rename put that in `queue.txt`'s place. So `queue.tmp`'s size as
    the storage has it (FatFs's `f_stat` on the card) must be what the sink took before `queue.txt`
    goes. One that isn't whole is removed, and `queue.txt` stays as it was. Then a rename that fails
    keeps a whole `queue.tmp`, whether or not `queue.txt` has gone. A kept `queue.tmp`, or one the boot
    read, takes `queue.txt`'s place before anything opens it for writing (`QueueStore::settleTemp()`):
    a cut in that write, or an edit that dropped it, would leave none. FatFs is asked first: a rename
    it said failed may be done in its view all the same (its directory sector written again by the
    next call), and `queue.txt` is then the queue, which removing would lose; a question the card
    fails, and nothing is done. Until it can, nothing is written over it, and the saver tries again
    10 s on, then twice as long each time (3.8). And at the boot's first save, a `queue.tmp` with no
    `queue.txt`, whatever the boot made of it, takes that name first (3.8), before the rule below
    would remove it as a leftover.
  - **The cut-rename rule (2.12.6) holds for `queue.txt` on the card** (2026-11-05). A rename that
    fails, or is cut, between its two directory writes (the two entries in different sectors of
    `/.player`, which has more than 16 entries then) leaves `queue.txt` and `queue.tmp` on one chain,
    in FatFs's view at once. Before, the next write of `queue.tmp` (`FA_CREATE_ALWAYS`) or a remove of
    either freed that chain under the other, and the queue went in a later session. Now
    `tagstore::prepareTmp()` sends such a `queue.tmp` to a twin (`queue.xl1`: a rename frees nothing)
    before it is opened for writing, and `tagstore::replace()` renames `queue.txt` to a twin, not
    removes it, while it shares a twin's chain: the twins stay until a disk check parts them, and are
    removed then (`collectTwins()`). The session's first write asks: a `queue.tmp` left over, and the
    twins counted; while there are none, a commit removes and renames as ever. A commit or a settle
    that fails counts them again before the next write, since a rename FatFs said failed may have
    made one all the same.

MEASURED on the host, the rig above with the look and the breaker in it (3.8), the tree before (main
at 96ba08b) and after, a fault for the time named, a read with no answer the card is back from at
once, `queue.txt` on the card after the session and at the next boot, the card mended:

| Card | Before | Now |
|---|---|---|
| `queue.txt`'s first sector, a read error or no answer, once; a 2-line queue, 6 tracks | 6 lines: the whole library, for good | 2 lines, at its place: the second read has it |
| The same, a read error or no answer, lasting; restarts in 180 s | 6 lines; 0 restarts | Queue empty that session; 2 lines, at its place at the next boot; 0 restarts |
| The last sector of a 36-line queue, 306 tracks, a read error for all of `setup()` | 306 lines | 36 lines |
| A last sector holding only the last line's tail, a read error or no answer, once or lasting; 15 lines, or 16 with T alone | 14 lines, or 15 | 15 lines, or 16 |
| T alone (D and `library.idx` gone, or D failing its checks), a 6-line queue, T lists 4 | 4 lines | 6 lines |
| T alone, a 36-line queue, T lists 4 of 306 | **4 lines, 2 s after the boot** | 36 lines, 36 entries from the start |
| The same, the session cut before its walk, the next boot loading the same library | 4 lines | 36 lines |
| No records, `/music` walked, a folder failing to read for `Library::begin()` alone, 36 lines | 31 lines | 36 lines |
| No records, `/music` itself failing likewise, 6 lines | 0 lines | 6 lines |
| T alone, playing a line by its path through the update step | (the line was gone) | The same file plays on: no start, 6 of 6 lines back with library ids |
| T alone, an add or an Auto DJ pick before the walk | 5 lines (4 and the pick) | 7 lines (6 and the pick) |
| T alone, a pause on a line by its path, a reboot | (the line was gone) | Back at that line and second |
| No fault: nothing wrong | 12 sectors read at the boot, 0 written | The same |
| No fault: a new T without a file also gone from the card, a pause, a reboot | 5 lines; 13 sectors; line and second back | The same, 15 sectors (one question, one read more) |

A fault at each card read over 38 card states, run by run against the tree before: **queue cuts 35 to
0 at 6 tracks (3,060 boot runs) and 734 to 0 at 306 (26,364 boot runs); 14 to 0 of 1,702 lasting sectors.
Guard restarts 0 before and now in each**, the look keeping every read with no answer, and the 2,022
session runs match line for line. In 32 and 1,408 of the boot runs the file ends a line shorter: the
listener's, where before the whole library went over it. No run has fewer tracks.

The same at 6 tracks with the card silent past its init, so the mark stands and a remount comes of it,
each run long enough for the walk's and the scan's 60 s retries:

| Silent for | Queue cuts, 3,060 boot runs | Restarts, those runs | Restarts, 2,022 session runs | Restarts, 1,702 lasting sectors |
|---|---|---|---|---|
| 2 s | 37 to 0 | 159 to 3 | 608 to 608 | 436 to 322 |
| 8 s | 42 to 0 | 7 to 196 | 588 to 588 | 293 to 489 |
| 20 s | 42 to 0 | 7 to 184 | 588 to 588 | 293 to 385 |

The boot's restarts turn on who asks the card next. Within the file's tries and `restore()`'s `echoNow()`,
about 4.6 s on the rig and 8 s on the device, where a failed init takes longer, the remount comes before any
job. Past them nothing of the queue's asks in an unread session, so the walk's first call, or its retry 60 s
on, is the remount, and that restarts. Before, the default queue's save took it, at 2 s and every 10 s after:
the same save that went over the file. (A cut counts only a shorter file, and most of these cards' queues are
the library's 6 tracks, which the default queue replaces unseen.) The rig has no Auto DJ index and no
waveform index; on the device their reads ask first where they can, so it restarted less (**Device check**,
below).

MEASURED likewise for the last two (2026-11-05, on d8b7af9 and the commits over it, before main's
#38 came under them: "Before" there is #37 with none of 3.8's save check), on a rig rebuilt for them: the firmware's own
`QueueStore`, `CardFat`, `lib/core` and FatFs over a modelled card, the boot's queue lines as
`setup()` has them, and the VFS modelled call for call on Arduino-ESP32 3.3.12's `vfs_api.cpp`
(newlib's 4 KB buffer, a close that says nothing). A disk write refused is one the card refused
twice (the wrapper writes again once). The listener's queue is not the default one, and is lost
when the next boot finds the default queue:

| Card | Before | Now |
|---|---|---|
| No PSRAM for the read's block or the queue's, for `restore()`; 6 lines, 12 tracks (or shuffled) | Not whole: the default queue, 12 lines, over it | Unread: nothing written; 6 lines at their place at the next boot |
| The same, 36 lines of 306 tracks | 306 lines | 36 lines |
| Each of `restore()`'s 3 allocations (the FIL, the read's block, the queue's) refused once, in turn; 4 shuffled | 2 of 3 lose the queue; 3 of 4 | 0: the read after the first wait has it |
| The same from that allocation on, through `restore()` | 0 of 3 (unread: `queue.tmp`'s FIL refused too) | 0 of 3 |
| An edit, then each disk write or read of its write refused in its turn: once, lasting, or with no answer; then a cut 1 s later, or 40 s on and the power-off flush, or a cut in the retry's write, or an edit that drops the retry's write and a cut; 6 lines of 12 tracks, 100 of 120 | **38 of 236 runs and 46 of 260 lose the queue**: 32 and 36 with the commit taken as done (`queue.txt` cut or empty), 6 and 10 after `couldn't replace` (no file left) | 0 of 412, 0 of 436 (more calls to fail: the questions) |
| Of those, only a whole `queue.tmp` kept after a failed rename (the change alone) | | 33 and 41: what the close leaves isn't seen |
| ... and `queue.tmp`'s size asked after its close, nothing settled before the next write | | 0 and 5: all a cut in the retry's write over the kept file |
| The boot finds `queue.tmp` alone (a cut between the remove and the rename) and writes it again 2 s later; a cut in that write, or an edit that drops it and a cut; 100 lines of 120 | No whole file: the default queue | `queue.txt`, 100 lines: put in place before the write |
| The rename failed, then a read the retry's settle asks failed too, and a cut in the retry's write, each of its first 7 reads | (lost at the first) | 0 of 7 lost (asked through the VFS instead of FatFs: 2 of 7) |
| No fault: a boot, an edit, its write (the session's first) | 13 disk reads, 11 writes | 35 reads (`queue.tmp` and the twins asked, the size), 11 writes; each write after it 2 reads more |

And on a second rig, the review's, which adds `/.player` with 13 or 29 files more (so the two entries
of a rename fall in different sectors), a power cut that drops open files, the decoder's read with no
answer, a FAT check after each run (a cluster in two chains, a chain through a free one), and two later
sessions (an edit, a cut in its write, a boot; another file written, a boot) that must still find the
queue. Twins on one chain are the rule at work, counted apart:

| Card | Before | The first version of this | Now |
|---|---|---|---|
| Each disk write or read of a commit refused in its turn (6 kinds), 100 lines of 120, one sector of `/.player` | 10-19 lost at the next boot, 9 later | 0 | 0 |
| The same, `/.player` in two sectors, the session going on | 10 lost, 2-4 later, 2-4 FAT damaged | 0 lost, **3-8 later** | 0 (3-5 runs leave twins) |
| The same, a cut 1 s after the fault | 25-31 lost, 18-21 later | 0 lost, 3-6 later | 0 (3 leave twins) |
| Two faults around a commit, every kind and place, 6 lines of 12, five endings; one sector / two | 350-590 / 660-1,364 lost (and 72 later) | 0 / 462-702 later | 0 / 0 of 7,185 and 9,048 runs each |
| The update step's carry, two faults; one sector / two | 384 / 608 lost | 0 / 619 later | 0 / 0 of 7,854 and 10,500 |
| The boot finding `queue.tmp` alone, beside a `queue.txt` it couldn't read, or beside a cut one, then a fault in its writes; four endings (12 sweeps) | 10-67 lost in 10 of them | 6-12 later in each | 0 |
| Twins already on the card (on `queue.txt`'s chain, on `queue.tmp`'s, on each other's, parted by a disk check, four pairs), single faults; 5 layouts of `/.player`, four endings | | | 0 of 35,424 runs (parted twins removed at the first write) |
| PSRAM refused a FIL's size after the boot, an edit | Saved | Saved | Saved (the first version of this round: not saved) |

Those tables came before main's 3.8 was under this, and their rigs weren't run again. MEASURED on main's tree since (439c86d against 35662de), on the
rig the queue's last work left, with 3.8's look, breaker and guard in it. Its scenarios print the same, line for line. A fault at each card read over 50
card states, 6,006 runs and the lasting faults: the same run by run. A fuzz across sessions (faults in reads and writes, once and lasting, silent or
not, a re-seat; edits, update steps, restarts, cuts): 0 bad of 6,100 runs, and over the 2,300 run on both, the same guard restarts (92 and 182, 2 in a
row at most), so the card's new questions don't bring the guard on sooner. The first review's fuzz: 0 bad of 9,000. And a sweep made for the rebase:
each disk write and read from the boot's end through an edit's save, refused once, twice, for good, or with no answer; a card with `queue.txt` alone,
`queue.tmp` alone, `queue.tmp` beside a cut `queue.txt`, a cut `queue.tmp` alone, or a leftover beside a whole `queue.txt`; `/.player` in one sector or two; four
endings (a cut at 3 s or 14 s, a flush 60 s on, the fault lifted); two later sessions that must still find the queue:

| Queue | Main | Now |
|---|---|---|
| 4 lines | 70 of 2,784 runs lost, all `queue.tmp` beside a cut `queue.txt`: its first save empties the whole copy | 0 of 2,960 (`kept as a twin` 118 times) |
| 180 lines, past the VFS's buffer | 131 of 16,704 lost: 99 at the next boot (94 `queue.tmp` beside a cut `queue.txt`, 5 with `/.player` in two sectors), 32 at a later one (two sectors) | 0 of 16,880 |

- **The queue file's costs, left as they are.** A line by its path has its file's name for a title, and
  no artist, album, cover or Auto DJ row; Go to album says the library isn't ready. The boot's questions
  are one `f_stat` per line the library doesn't list: about 3-5 ms over the cached directories, about 30
  ms cold (ESTIMATED from 3.2.1's sector times). Each read asks from the first line, so a line past what
  5 s reaches stays in the queue until those before it are listed or gone, even if its file is gone: it
  fails to play and is skipped, as any file gone. In a session with `queue.txt` unread, a play or an add
  replaces it, about 2 s later: Now Playing and the Queue tab say a restart may bring it back (in words
  that say at startup, for a read back's fault too), but nothing stops the listener (Auto DJ waits on an
  empty queue: `Wait::Empty`). **A boot that can't read the file, on a card silent past its init, can
  restart**, when nothing else asks the card before the walk: the walk's first call, or its retry, is the
  remount, under a job. On the device: silent 20 s with no Auto DJ index, and not at 8 s or with an index
  (below). A fault that doesn't last: one restart, and that restart brings the queue back. One that does:
  two, then a boot that holds the card jobs (the breaker, 3.8), its queue empty, the file whole. Nothing is
  lost, where before the file was replaced. A question with no answer at the update step's read back is that
  read's error when the card is back at once: the line stays by its path until the next read of the file
  asks, and nothing restarts. **On a card silent past its init such a question loses that step's save**, so
  the next boot builds again (MEASURED, on the rig and on the device, and none of it in the tree before, where
  a file gone needs no read), **and can restart the player once**: on the rig silent for 1 s, at once, under
  the save, and 3 and 8 s at the next job's first call, the scan's rest's retry 60 s on, with no index; on the
  device, 3 s with an Auto DJ index, no restart, the remount coming after the failed save with no job under
  way. The queue is flushed, the
  breaker counts it, and it doesn't repeat; the same holds for a read of
  `queue.txt` there, which is older. No PSRAM for a line's path
  (`Restored::held`): the queue goes without it, and the file is kept (`keptFile()`), with what that costs:
  the update step's jump comes back for that session. Their paths stay in PSRAM through the update step's
  build (not in `alsoFreed`), so a memory check that comes up short defers to the build at the next boot,
  as it does for anything else. No PSRAM to read the file at the boot costs the session its queue (up to
  1.4 s of waits and three more reads first), in the words of a card read failed at startup, and the update
  step doesn't read it again (`fileUnread()`), as for the card's fault. Each write of the file asks FatFs for
  its size once more (2 sector reads on the rig, which has no cache), and a session's first write asks about
  `queue.tmp` and the nine twin names (20 more), as does the first after a failure; on the device those are
  the cached directory sectors (MEASURED: its first write 1 card read more, each after it none: the device check
  below). With twins on the card, each commit asks the same (with 8 twins, about 22
  reads a commit on the rig; 0 on the device with 2). Those questions go through a FIL and a FILINFO kept from the boot
  (`QueueStore::CardQuestions`, about 4.4 KB of PSRAM for the session), so none fails later for want of
  memory; a boot with none for them takes them at the first write, which waits until it can. While a kept
  `queue.tmp` can't take `queue.txt`'s place (a rename the card keeps refusing), no edit is saved: the card
  keeps the last whole queue. Twins stay on the card until a disk check on a PC: the console says so (`it
  wants a disk check`), no screen does (nor for `library.idx`'s: the Library row's word above isn't built),
  and after nine of them `queue.txt` can't be replaced, as 2.12.6 has it: about five rename faults with no
  disk check between. The rule takes a disk check that copies a shared chain apart; one that truncates the
  second file instead (as dosfstools' `fsck.fat` may) and picks `queue.txt`, while it still shares a twin's
  chain at a session's end, would leave it not whole, and the boot's default queue would go over it. The
  sweeps never ended a session in that state (only twins share, or `queue.tmp` and `queue.txt`, which the
  boot reads as `queue.tmp`).
- **The card guard** (3.8; the trap of `docs/AUTODJ.md` 6.6): none of the rules for the records
  and the library reads anything after the boot (the queue's file does: its costs, above), and a
  held session has no job for a remount to restart it under. A read with
  no answer the card comes back from at once is read once more in that call, and when that
  fails too it is a plain read error here (the look and its second try, 3.8), so these rules
  are what answer it, with no remount. A card silent past its init still gets one:
  with a job's step under way a restart, which the breaker (3.8) bounds at 2 a power-on; with
  none the records opened again and the jobs begun again, which the read stop (3.8) bounds. A
  compaction that failed on its read has ended, so a remount after it, a real re-seat's too,
  restarts nothing and opens the records again, as before these rules. (They first stopped the
  jobs at such a remount until the next boot, before the look and the breaker.)
- **Device check** (2026-11-03 and 04, of these rules alone, before the look and the breaker of 3.8: a Core2 v1.3 and a spare 32 GB card of 19,412 tracks, nearly all very short (two in `/music/zz Bench` run over a minute), whose T holds no records, never the music card; temporary builds). MEASURED, first with reads failing above the
  driver: (1) `tags.bin`'s first sector: `D unread`, `library.idx` loaded, no walk, both files unchanged, Rescan's
  note, and a reboot with the fault off read nothing again. (2) `library.idx`'s: `library.idx unread`, built from the
  records for the session, the library whole, the file unchanged, a marker kept. (3) `/.player`'s directory: `/music`
  walked for the session, tracks by their paths, Rescan's note on the Library row; with `/music`'s too: an empty Library
  tab with that note, whose Try again restarts. (4) Each with no R1: no restart in 3 minutes. (5) A body sector
  of `tags.bin` under a compaction: `compaction FAILED`, no restart. (6) The worker's stack, below.
  Then with the switch inside `sdCommand()`, no command reaching the card, so the driver's own waits (no data
  token: 3 x 500 ms spinning under the SPI lock; no R1: 3 x 100 ms), log lines and mark; and the same switch on main,
  the control:

  | Failing | main | Now |
  |---|---|---|
  | `/.player`'s and `/music`'s directories, until `Library::begin()` returns | 0 tracks; **`queue.txt` cut from 3 tracks to none, for good**; with no token D replaced too (3,661,520 B to 2,428,944 B) | 0 tracks for the session; `queue.txt`, `tags.bin` and `library.idx` the same by CRC within it, 0 writes; the next boot 19,412 tracks, 3 of 3 at the same position |
  | `/.player`'s alone, until it returns, no token | not run | `/music` walked, 19,412 tracks, 3 of 3, the files the same by CRC, 0 writes |
  | `tags.bin`'s and `library.idx`'s first sectors, for good, no token | 0 tracks, `queue.txt` cut to none, D and `library.idx` replaced | With a queued album's folder failing too: `/music` walked, 19,410 tracks, 1 of 3 restored, `queue.txt` the same by CRC; the next boot 3 of 3 |
  | `tags.bin`'s first sector, for good, no token | D none: 19,412 added, every file to be read again (1,661 read, 2,806 writes in 90 s) | `library.idx` loaded, no card jobs; a track plays, a queue edit saves, 0 underruns, no read of it after the boot |
  | The same, no R1 | a restart every 8.4 s | no restart; the same |
  | `/.player`'s directory, for good, no R1 | a restart every 35 s, 0 tracks each boot | no restart, `/music` walked |
  | `library.idx`'s first sector, for good, no token | built and saved, the same bytes: browsable after 14.7 s, one boot | the session's build at every boot (above the driver, the first run: 18.3 s, 13.7 s with no R1) |
  | A body sector of `tags.bin` under a compaction, a walk to merge, no R1 | a restart, and D replaced from the journal alone: 3,661,520 B to 568 B | `compaction FAILED`, no restart, 3 boots of 3; `tags.bin` the same by CRC in that session, the switch stepped aside for the read |
  | `walk.jnl`'s first sector, for good, no R1 | not run | `D unread`, no card jobs, no restart |
  | `tags.bin`'s body in a boot's build, the marker set, no R1 | not run | `FAILED as they were built`, `library.idx` loaded, the marker kept, 0 writes |
  | `tags.bin`'s first sector, once, either kind | not run | read 2 times, the last whole; the jobs run, no restart |
  | `tags.bin`'s first sector from a remount on, at the guard's reopen, idle | not run | `D unread`, the jobs COULDN'T begin again, no restart |

  What main does here is its worst: T holds nothing, so what the records would have listed is gone; the table
  above this list has the scale with T. And a cut needs the fault to end, or two sectors at once: under a fault that lasts on
  `/.player`, main's `queue.txt` can't be written either. **Found, before the look (3.8's device check says what changed):**
  - **A restart after all:** no R1 at the first card read inside the compaction's `FolderCursor::begin()` (2 sectors
    or so of D: the pass goes on to open `walk.jnl`, a remount, before `compactUnread_` is set, and the guard
    may run first): 3 boots of 9 restarted, the rest held, and each boot after a restart held. No harm in the logs.
    The screen was dark, so the compaction ran at the loop's priority, time-slicing with it; by reading, lit it runs below the loop and loses that race more often. Not run lit.
  - **Clusters lost:** a compaction failed with no R1 at a sector half way through D loses 3 clusters, 48 KB, at each boot of a lasting fault (`@count` before and after, twice over; by reading `hidx.tmp`'s, whose entry never gets its first cluster, so as much as the first pass had written: more further into D, none at the race's read above, which wrote 2 sectors; neither counted), and only a disk check gets them back. `@status`'s `free=` is FSINFO's and doesn't show it.
  - **The worker's stack:** 1,632-1,980 B left after a compaction failed with the driver's log lines on that stack: 6.3.1's "under 2 KB left is a finding" (L4's item 6), over its 1 KB failure. Main's same path wasn't measured. A
    whole compaction: 2,184 B on main, 2,076-2,080 B here, about 100 B deeper as estimated.
  - **Playing with `/.player` failing for good:** no R1: a long track is cut at each try of the queue's save, every 10 s. No token: each try holds the loop about 3 s, every 10 s, and the track stops for about 1.4 s of it, once the ring's 1.4 s have run out: 721 underruns in 81 s of track. Covers' card copies and the Opus open cache's saves fail there too (a cover's copy up to 4.5 s; the Opus save tried about every 11 s). No comparison with main on this card: it has no tracks there.
  - **Words that misled:** `gs` still says `ABSENT, it fails its checks` of a D it couldn't read, and that the
    walk and the scan make it again in a session that holds them. Nothing acts on it.
  - **Left unexplained or untouched:** the run as a whole ended 30 clusters short of its start, on both firmwares, and only the ones above are placed (no `@count` between the last of them and the end). `opus.idx` can't tell a read the card fails from no file (`no cache yet`), spends a boot's first waits, and its save would replace the file with this session's entries: not seen healed. Sessions of very short tracks under a lasting fault paused by themselves (`Auto DJ: the next track is ready, press play`), with no healthy session of them to compare.

  **Not run on a device:** a T with records (where a session's walk also costs its tags); a compaction fault with no data token, with the screen lit or under a track playing, in its second pass or in the boot's compaction before a build; the driver's fast failures (a data error token, a CRC, an R1 error); `library.idx` alone, and `/.player`'s and `/music`'s directories for good, on the driver's path; a sector of `library.idx` or of a directory that fails once (the one try at `/.player`'s: its failure went to the Opus cache's read, before the library's); a walk that meets a bad sector of D with no compaction first (the restarts above are the rig's); `tags.jnl`, T, `tags.tmp`, `library.tmp`; a fault under the update step's build; playing over Bluetooth (the faults above played in silent test mode); a real failing card.

- **Device check, the queue's file** (2026-11-05: a Core2 v1.3 and the spare 32 GB card of 19,413 tracks, never
  the music card; c3d4d86 and 3.8's temporary switch inside `sdCommand()`, whose console also made the
  card's changes: a T of 2 records and its root, `tags.bin` and `library.idx` removed, a file removed. Silent
  test mode). MEASURED:

  | Failing | On the device |
  |---|---|
  | `queue.txt`'s first sector, for good, no R1 | `read 4 times, and each failed`, `queue.txt unread`, 2.9 s of setup in it, `kept` 4; Now Playing and the Queue tab empty, with Card read failed at startup; no restart through the walk. A boot with the fault off: 4 of 4, at its line by NVS, `resume point: 0:12 into 2`, the file the same by CRC |
  | The same, no token | The same, 7.5 s of setup in it, `kept` 0: the card answers, and each read waits 1.5 s |
  | The same sector, once, no R1; no token | `read 2 times, and the last was whole`, the queue, its line and its second as they were; 0.6 s, 1.7 s |
  | No fault: T of 2 records, `tags.bin` and `library.idx` removed, 6 lines | `built from the records in 13 ms: 2 tracks`; `restored 6 of 6 ... 4 by their paths ... (4 the card has, 0 it didn't say)`, 6 entries |
  | A line by its path played and paused at 0:12, a reboot mid-walk, one queued file deleted | `restored 5 of 6 (1 no longer there; 3 by their paths ...)`, `resume point: 0:12 into 2`; the file written, 5 lines. Now Playing: the file's name, Unknown artist, (loose tracks), 0:12 of 4:00 |
  | That line played on from 0:12 through the walk and two update steps (fences of 13.9 s and 16.5 s) | Position 41, 81, 121, 156, 197, 232 s, no start, 0 underruns, 0 breaks, 5 of 5 each time; the scan's 19,411 files and a third step, 5 of 5; the walk, the scan and the steps with no restart |
  | The folder of a line the library never lists (a name starting with a dot), no R1, once, at the boot's question | `1 by their paths ... (0 the card has, 1 it didn't say)`, `kept` 1, no restart. The Queue tab: its file's name |
  | The same at the update step's read back | `after the rebuild, by their paths ...: 0 the card has, 1 it didn't say`, 3 of 3, `library.idx saved`, no restart |
  | The same, every command silent 3 s after it | `1 it didn't say`, 3 of 3, `library.idx COULDN'T be saved (the next boot builds again)`; the remount came after that, no job under way: no restart |
  | `queue.txt`'s first sector, every command silent 8 or 20 s after it, once or at every boot, with an Auto DJ index | About 8 s of setup in it, `queue.txt unread`; no restart: at 8 s the card is back for Auto DJ's open at the boot, at 20 s for its try at +12 s, each before the walk. The queue empty for that session; the file the same by CRC |
  | The same, 8 s, no Auto DJ index (the root naming T alone) | `Waves`' read in setup took the remount: no restart. The queue empty for that session |
  | The same, 20 s, once, no index | `with a card job under way: restarting` 40 s in; `nothing to save`; the next boot: the queue back |
  | The same, 20 s, at every boot, no index | Restarts counted to 2 (one of them the run before's), then `the guard restarted 2 times in a row`, no card jobs, Card read failed at startup on the screen, no restart in 6 minutes. A boot with the fault off: the queue back, the same by CRC |

  **The loop task's stack,** `ui`'s least left of 8 KB, the driver's log lines on it, against `loopstack::kMinLeft`'s 1,536 B:
  no fault 3,776-3,784 B; `queue.txt`'s sector, no R1 3,632-3,776 B, no token 3,532 B, DO low 1.5 s 3,632 B, silent 3,548-3,600 B; the
  boot's questions 3,468-3,492 B; the read back's no lower than the boot's; **`/.player`'s directory, no R1, the file's open among
  10 faults kept: 3,328 B, the lowest.** ESTIMATED from the ELF's frames before the run: about 5.1 KB deep, 3 KB left (`restore()` 992 B,
  `FatFile::openRead()` 336 B, `f_open` 624 B, the look and the log line inside it about 2.1 KB); the run came to 4.9 KB.

  The first run's reboot came back at the file's own line, its second dropped: this card's `queue.txt` had been put back by hand,
  older than NVS's position, which then isn't paired with it (as with no fault: a control showed it). Written once, every run
  above found its line by NVS. **The card after:** `tags.bin`, `library.idx`, `queue.txt`, `opus.idx`, `device.txt`, `plays.jnl` and
  the root the same by CRC as before the check (the first three put back from copies), and `@count` 14 clusters (224 KB) fewer, not
  placed: the session's reboot mid-walk is the likeliest. The board: c3d4d86 with no switch, the spare in it.

  **Not run on a device:** a real failing card or a pull at this read; a read back's fault in `queue.txt` itself; `queue.tmp` standing in; no PSRAM for
  a line's path; a shuffled file; a line by its path over Bluetooth; a question silent at the read back with no Auto DJ index, where the rig restarts.

- **Device check, the queue's memory and its writes** (2026-11-05: a Core2 v1.3 and the same spare card, never the music card;
  439c86d with 3.8's temporary switch and four more of its kind: every block of the boot's read of `queue.txt` refused, or the next
  one; the next rename of `queue.tmp` failed; its next size said short; a directory entry's sector as the switch's target. Silent test
  mode). MEASURED:

  | Failing | On the device |
  |---|---|
  | Every block of the boot's read | `no PSRAM for its read: read 4 times, and each failed`, `queue.txt unread (no PSRAM for its read)`, 1.5 s of setup in it; Now Playing and the Queue tab empty, with Card read failed at startup; the file the same by CRC through the walk, a minute on. A boot with the fault off: 4 of 4, at its line by NVS, `resume point: 0:12 into 2` |
  | The next block only | `read 2 times, and the last was whole`, the queue, its line and its second as they were |
  | `queue.tmp`'s rename after an edit, `queue.txt` gone; the reset 1.3 s on, no flush | `couldn't replace ...: /.player/queue.tmp kept, whole`. The next boot: `restored 3 of 3 tracks from /.player/queue.tmp`, the edit in it, at its line (its second dropped: NVS's was paired with the file before the edit). Its first write: `queue.txt` the queue, no `queue.tmp` |
  | The same, left on | 10 s on, `queue.tmp` in place first, then the new write: `queue.txt` the edit's, no `queue.tmp`, 1 failure counted |
  | `queue.tmp`'s size said 5 B short | `isn't whole after its close: 210 B there, 215 written`, `it stays as it was`, `queue.txt` the same; whole 10 s on |
  | The next free cluster's first sector, one write's (R1 error, as below), in the close | `isn't whole after its close: 0 B there, 215 written`, as above (3.8's size check, asked of FatFs now) |
  | The same for good, no `queue.txt` | `0 B there, 178 written`, no `queue.tmp` left, FatFs on to the next cluster: whole 10 s on |
  | The same for good, a boot: no `queue.txt`, a cut `queue.tmp` | `not a whole queue file, ignored`, the library's first 5,000 tracks, its first save refused in its write; 387 KB whole at the retry |
  | The FAT sector of the old `queue.txt`'s first cluster, alone, for good | `queue.tmp kept, whole`, one remount, whole 10 s on, later saves as ever; a cluster lost. The stack's least here, below |
  | 13 small files more in `/.player`; queue.tmp's entry's sector, refused twice (the rename's second write, and again at FatFs's next call), `queue.txt` gone before it | `queue.tmp kept, whole`; the remount and the settle at the retry: `/.player/queue.txt and /.player/queue.tmp shared a chain ...: /.player/queue.tmp kept as a twin`, `1 copies of queue.txt share a chain`; the new write replaces `queue.txt` by a twin: `queue.xl1`, `queue.xl2`, `queue.txt` the edit's |
  | Those twins, the next boots | `restored 3 of 3`, at its line by NVS; first write `2 copies of queue.txt share a chain ...: it wants a disk check on a PC`, the queue right at each boot, `tags.bin` and `library.idx` the same by CRC |
  | `queue.xl3`, a small file on a chain of its own (as a disk check would leave one) | Gone at the session's first write, `queue.xl1` and `xl2` still there |
  | `queue.txt`'s entry's sector, for good, twins on the card, a track playing | `queue.tmp kept, whole`; a remount at once, the second at the Opus cache's save 7 s on, then `writes kept failing`; `couldn't write /.player/queue.tmp: it holds the queue, and couldn't take queue.txt's place` at waits of 10, 20, 40, 80 s (saying up to 160 s), the track on to its end, 0 underruns; the session's Auto DJ picks not saved. A boot with the fault off: `queue.txt` as it was, 5 of 5, at its line by NVS; the first write removed the `queue.tmp` left over |
  | `chkdsk /f` on a PC (Windows 10, an admin prompt), after those | `\.player\queue.xl2 is cross-linked on allocation unit 30618`, `Cross link resolved by copying`; every file the same by CRC after it; 874 clusters in lost chains freed, 871 of them older than this check |
  | Back in the board, a session's first write | No `copies of queue.txt` line; `queue.xl1` and `queue.xl2` gone, 2 clusters freed; `queue.txt` the edit's; `tags.bin` and `library.idx` the same by CRC |

  **What a save costs here** (`gwF?`'s card reads and writes, idle, the walk over; the cache in front): a session's first write 1 read and 11 writes, each
  after it 0 and 11. With 2 twins, 2 and 12; each after it 0 and 12. **The loop task's stack,** against `loopstack::kMinLeft`'s 1,536 B: 3,776-3,780 B
  through the rows above (the boot's own), 3,676 B the FAT sector's row. **A session's first write through `flushNow()` from the tap on Restart at
  160 MHz, the deepest ESTIMATED above, twins on the card:** 4,444 B left during it, in 35 ms, read by a line in a temporary build; about 3.7 KB deep with
  the tap's own frames. **Image:** `.iram0.text` 124,883 B, unchanged; static RAM 58,344 B, 8 B more.

  **The card after:** `tags.bin`, `library.idx`, `opus.idx`, `plays.jnl` and the root's manifest the same by CRC as before the check, `device.txt` the firmware's
  label, `queue.txt` the check's last queue (NVS paired with it). On the PC after `chkdsk`, the 13 small files, the backups and an `opus.idx.tmp` removed (the last
  row's refused save left it: that save's own close-then-rename, above); the board removed the twins. Before `chkdsk`, `@count` was 18 clusters (288 KB) fewer than
  at the start: those 13, the twins' chain, that file, and 3 lost (the FAT sector's row one, 2 not placed). After it all, 1,202 more: the backups' 331, and 871 in lost
  chains older than this check, which `chkdsk` freed with its 3. The board: e532239 with no switch, the spare in it.

  **Not run on a device:** a real failing card or a real shortage of PSRAM (the switch refuses this one block); a cut in a write (the resets above come after the
  fault's write, not inside one); a shuffled file; a nine-twin card; a disk check other than Windows' (one that truncates a cross-linked file instead of copying it: above).

- The queue is then restored (`QueueStore::restore()`; **The queue's file**, above).
- **A power cut mid-save:** if `library.idx` is missing and `library.tmp`
  loads with a good checksum, it is used and renamed (power went between
  the remove and the rename). `queue.tmp` already follows this rule.
- `LibraryIndex::Load::Stale` no longer happens at boot: the path
  signature isn't computed any more.
- **`device.txt`** (2.15) is rewritten here when its content would change
  (a new firmware): one small write.
- **A plan** present (`pending.bin`, or a valid `pending.tmp`: 2.12.5):
  the Library tab's status line says the last transfer didn't finish.
- **Cut renames** of the device's own files are settled here, before
  anything is written (2.12.6).

#### 3.2.3 The validation walk (the card worker, every boot that doesn't hold the card jobs, about 2 s after the UI's first frame)

**The lister.** FatFs `f_opendir`/`f_readdir` on `"0:/music/..."` (the SD
driver mounts drive `"0:"`). `FILINFO` gives `fsize`, `fdate` and `ftime`
in the same directory read, so there is no `stat()`. The LittleFS
fallback keeps today's POSIX walk, with `st_mtime` packed into a FAT time.

**One folder at a time:**

1. Read its entries into a PSRAM scratch of at most 64 KB, then close
   it: one DIR open at a time.
2. FatFs's `DIR` and `FILINFO` objects live in PSRAM, allocated once per
   job; FatFs puts its long-name buffer (512 B,
   `CONFIG_FATFS_LFN_STACK`) on the caller's stack for each call, which
   the worker's stack budget counts (3.3.4).
3. Sort the entries into the canonical order (2.6.8). `/music` with 705
   children is about 28 KB. **A folder bigger than the scratch** (the
   contract allows about 2,000 entries, 2.8.4, and a listener's flat
   `Singles` folder can hold more) is listed in passes: each pass reopens
   it and keeps the smallest names greater than the last one emitted, as
   many as the scratch holds. Names in a folder are unique, so the passes
   emit every entry once, in order: a 3,000-file folder (about 135 KB of
   entries) takes 3 passes, about 0.3-0.6 s each (its 560 or so
   directory sectors are more than the sector cache holds). **The walk
   never emits a folder out of order**, since `walk.jnl`, the compaction
   and the build are all merges of sorted runs.
4. Its digest: FNV-1a 64 over (name, size, fatTime) of its audio and image
   files, and its count of other files.

**Comparing with what the device knows:**

- D's device-private folder table (`DFLD`) is streamed in step with the
  walk through an 8 KB buffer: both are in pre-order.
- **Equal digest:** nothing to do for that folder. This is the normal
  boot.
- **Different digest:** merge its files against D's records for that
  folder (a seek to the folder's range).
- **The first walk after a commit** (D's walk identity differs from the
  root's): merge against T's records too, one near-sequential pass over
  T's FOLD, RECS and STRS (about 3.9 MB, 2.3-3.3 s at 20k).

**T's records, per file** (2.9 rule 1): size and time equal is a match;
size equal and time different is *doubtful*. A doubtful file is written
to `walk.jnl` as Doubtful (path, Δ), not held in RAM (all 20k files can
be doubtful when a PC shifted every stamp), and its Δ goes into a
histogram of 256 slots (2 KB, `cardcontract::SkewHistogram`): exact
counts while at most 256 distinct values came, a Misra-Gries summary
past that (any Δ that half the pairs have is still in it). At the walk's
end the skew (2.3.4) is computed; when the summary was needed
(`needsRecount()`, a card with more than 256 distinct retouches), one
pass over the Doubtful entries first counts its candidates again exactly,
so the skew is 2.3.4's whatever the walk's order. Then one pass over the
Doubtful entries matches those whose Δ is the
skew, and gives the rest a qfp check (an open and two 4 KB reads, about
8 ms with the cache, ESTIMATED). A match is saved in D as a
confirmation, so it is paid once per file, not per boot. Worst case (a PC
that converted each stamp differently): about 2.7 min of checks once at
20k.

**Output:** `walk.jnl`, at most two sorted runs: the walk's Added (path,
size, time, Pending or Software), Changed, Gone, Doubtful, FolderCover
(the best image's name, rank, count, size, time, and whether T's ledger
lists it) and Confirmed (the commit); then the doubtful files'
resolutions (Confirmed or Changed). Nothing is written when nothing
changed.

**Cost:** about 9-11 s at 20k with the sector cache, 89-148 s without
(ESTIMATED). Each `f_readdir` holds the FatFs volume lock (`FF_FS_REENTRANT`)
for a sector or two: about 35 µs cached, 0.6-1.0 ms uncached.

**As built (2026-10-09, after N11's card on the device):** a step of the
walk is one folder's listing (3.2.6), and the card worker runs several a
hand-off, in slices (3.3.9). Before, a folder took three steps (entering
it and leaving it read nothing) and the loop handed one a pass: N11's 20k
card (2,591 folders) was 7,774 hand-offs, each waiting out the loop's
20 ms sleep with the screen dark, about 2.7 min for the walk this section
costs at 9-11 s. It is 2,593 steps now (host, `test_card_jobs`, on the
card's own shape), 432 hand-offs at 3 ms a listing. The device's worker
clock said about 15 ms a listing at priority 0 on the first walk (`gs`:
5,189 steps, mean 5 ms, 1,731 folders), the idle task's half of the CPU
and `walk.jnl`'s writes included (a 4 KB block and its `f_sync` about
every 6 folders on a first walk, some 430 at 20k). From those
(ESTIMATED; L2 measures): an unchanged card's walk at 20k 10-20 s (3-5 ms
a folder at priority 1: about 9-14 s with the screen dark, 11-19 s lit),
a first walk 20-30 s. Its start waits 2 s after the UI and for Bluetooth:
a page of the remembered headphones is a link being set up (3.3.9's
yield, and the 3 s after), which held the boot's walk about 13 s on
2026-10-08. A walk that fails says why (`the walk FAILED (the journal's
write)`, CardWalk's `errorName()`), runs again 60 s later, twice at most
a boot (a `gw` or `g0` walk that ends within the minute disarms it); and
until a walk lists the card into its records (no T in use, D never
walked: a first boot's, whose records are none at the failure and the
scan's files alone from its first chunk), no update step runs (3.8, 3.9).
The scan went on after that failed walk, and its update step built the
library from what the scan had read: 19,410 tracks became 204, saved.

#### 3.2.4 The PSRAM sector cache

**`lib/core/SectorCache` (portable; built, 3.2.7):** an LRU of single 512 B
sectors, 256 entries (128 KB of PSRAM: 128 sit at the knee of the user's
`/music`, 3.2.7), hashed by LBA. Multi-sector reads (file data) bypass it;
writes go through, and a cached sector a write covers takes its bytes (or
is dropped, if the write failed); it is cleared at mount.

**Installed (firmware; built in N10, `storage/SectorDisk`: 3.8):** a
diskio wrapper registered with
`ff_diskio_register` right after a successful `SD.begin()`, forwarding to
the SD library's non-static `ff_sd_initialize`, `ff_sd_status`,
`ff_sd_read`, `ff_sd_write` and `ff_sd_ioctl`.

- `sdcard_init` registers the stock driver, so the wrapper goes in after
  every mount.
- `storage.begin()` runs before `audio.begin()`, so no other task is
  inside a disk call during the swap.
- `probeCard()` mounts only to look and ends with `SD.end()`: no wrapper
  there.
- FatFs calls `disk_read` under its per-volume mutex; with one volume the
  cache needs no lock of its own.
- The SD driver under it is the framework's SD library with
  `sd_diskio.cpp` patched to wait out the card's busy after a write
  (`lib/SD`; 3.8, "The SD driver", 2026-10-09), and the wrapper's own
  rules write a refused write again once.
- The wrapper also keeps the card's identity at the mount and holds every
  remount to it: another card put in while the player is on is
  write-protected until a restart (3.8, "The card's guard").

**The hole hint** (2026-11-18; `lib/core/HoleHint.h`, `test_hole_hint`).
FatFs looks for a free cluster from the one after the last it allocated
(`last_clst`), one FAT entry at a time, wrapping; a remove (`f_unlink`,
`f_truncate`) leaves `last_clst` where it was. On the device's 32 GB card
filled to one free cluster (7,607 FAT sectors), a write that needed the
cluster the last remove freed read the whole FAT first, about 5.3 s under
the volume lock the decoder's reads wait on. On the device that was a queue
save of 5,589 ms, and the next track underran (148 underruns): on the
listening-stats firmware (v0.14.0-91), that visit's only queue save, right
after the stats file's failed `stats.tmp` had taken and freed the only
cluster (`test_hole_hint` M1's case). The queue alone does it too, on the
model: it writes `queue.tmp` before it removes `queue.txt`, so with one
free cluster two saves in a row read the whole FAT between them (M2; on
the device with main's firmware too, below). Each remove's TRIM (one
per run of clusters `remove_chain()` frees, after it counted them) now
also points FatFs at that run, from the wrapper's `CTRL_TRIM`:
`last_clst` = the run's first cluster - 1 (cluster 2: `n_fatent - 1`), the
rule FatFs itself applies when `f_open`'s `FA_CREATE_ALWAYS` frees a chain.

- Only when the free count is known and at most (FAT entries - 2) / 8,192:
  118 clusters (3.7 MB) on that card. With more room FatFs's order stays.
- Of the runs freed since FatFs last allocated, the lowest stays the start
  while each later one lies at most 8,192 clusters above it (64 FAT
  sectors): a fragmented chain is trimmed a run at a time, and a search
  from the lowest finds the rest within those sectors. A run farther above
  becomes the start, as a lone run does: a chain that took a lone low hole
  and then walked to the free run far above ends in that run, and the next
  search belongs there, not at the hole.
- `last_clst` is only a start: FatFs clamps it and takes a cluster only when
  its entry reads free. The hook writes no FAT sector, count or flag.
- On the model of that card (FatFs R0.15, `test_hole_hint`) the queue's
  saves read 3,804 and 3,806 FAT sectors in turn without it, 1 with it; a
  write after one that took and freed the only cluster, 7,609 and 1.
- On the device (2026-11-18, that card at one free cluster, nothing
  playing, eight queue saves of about 180 tracks): main's firmware read
  2, 0, 7,609, 0, 7,610, 0, 7,610 and 0 sectors from the card for them,
  each walk 5,285-5,295 ms with the loop held (from the second save on,
  any two in a row read the whole FAT); with the hint 2 and then 0 each,
  135-146 ms, one hole hint a save. Same card writes on both.
- **What it costs:** when the few free clusters are a run far from a
  cluster just freed (a card filled on a PC after `/.player`, stopped short
  of full), a write of more than one cluster takes the freed cluster, then
  walks to the run: a whole FAT (7,601 sectors, M9), where FatFs alone used
  the run at once. For the queue on M9's card that is once, when its text
  first needs two clusters (over 32 KB, about 400 tracks): the save after
  that walk frees a chain that ends in the run, and the run is the start
  from then on. Over 124 saves of a queue growing from 20 KB to 140 KB
  the model walks 1, 2 and 3 times on three such cards, FatFs alone 3, 7
  and 11 (M10). The first rule kept the lowest run wherever the later ones lay:
  the hole stayed the start, and every second save walked the whole FAT
  (M9: 1, 7,608, 1, 7,608, ...; M10: 54 of 124). The near limit's own
  cost: a file in two pieces far apart, freed low piece first, starts the
  next search at the high one, and the second write after it wraps to the
  low (5,708 FAT sectors for the two writes, 1,904 under the first rule,
  7,610 for FatFs alone: M8).
- **Not covered:** the first allocation after a mount when FSINFO's
  next-free came from a PC or older firmware (the boot's `device.txt`,
  5,281 ms on the listening-stats firmware, 2026-11-18; at the first boot
  of another firmware on that card, browsable 6,754 ms after the mount on
  main and 6,749 ms with the hint, against about 1.6 s on a card with
  room); FSINFO keeps the
  hint only when no allocation
  synced after the last remove. An unknown free count; builds without the
  wrapper.
- gc's `[cache] the card:` line counts the `hole hints`. `SectorDisk.cpp`
  doesn't build against another FatFs (`FF_DEFINED` 80286, `FF_USE_TRIM` 1,
  no exFAT): the hint relies on `remove_chain()` trimming after it counts,
  checked in ESP-IDF 5.5.5's `ff.c` and in `libfatfs.a`'s disassembly.

**What it speeds up:** every path lookup, the walk, the scanner's opens,
the decoder's FAT-chain reads on a seek (fast seek is off), a track's
open at a gapless advance. The decoder's longest wait for the volume lock
falls from about 50 ms to about 2 ms (ESTIMATED, metascan section 5.2).

#### 3.2.5 Boot and background costs (ESTIMATED; L0-L2 measure them)

| Step | 77 tracks (today's card) | 20k tracks |
|---|---|---|
| Mount, the root, the index header | about 0.2 s | about 0.2 s |
| Load `library.idx` | 5 ms (MEASURED) | 1.1-1.5 s |
| Restore the queue (`queue.txt`) | ms | 0.1 s (a short queue) to 0.4-0.5 s (a full queue since the cap: 5,000 lines, about 0.4 MB, `findTrack` per line; 1.5-2 s for the 20k lines before it) |
| **To a browsable library** | **under 0.5 s** | **about 1.5-3.5 s** |
| Instead, a build at boot (after a transfer, or a deferred one), before the UI | under 0.1 s | about 7-9 s, plus the journals' compaction (0-3 s) |
| Background walk, cached | under 0.05 s | 9-11 s, plus 2.3-3.3 s on the first walk after a transfer |
| qfp checks (only after a PC wrote times the skew rule can't explain) | none | at most about 2.7 min once |
| The update step's pause (3.4.2) | under 0.1 s | about 9-12 s idle, 11-14 s while an MP3 plays (a 20k-line queue; a full one since the cap is about 1-1.5 s less) |
| MPDJ's whole-file check | none (MPDJ v2 has none: each slot is checked as it is read, AUTODJ-INDEX.md 8.5) | none (v1's DJNB check was 3.5-5 s of reads, 6 MB) |
| The player's playlists listed (2026-12-08, the playlists' step 2a: at the Playlists view's way in, or a name pad's open with no list held; since step 2b at the playlist picker's way in too, at an add with no list held (the console's `Ya`), and again by a Playlists view under the picker once it goes, a pick or its ✕; since step 2c at a rename with no list held too (the console's `Yr`); at the listener's act, not the boot) | ms (a few playlists) | about 0.4-1 s at the cap of 200 playlists (each file's open, 2-5 ms, and its first sector) |
| A playlist's page read (its file whole, a `findTrack` a line, as the queue's) | about 60-70 ms at 500 lines | about 0.5 s at the cap of 5,000 lines |
| A playlist saved (its tmp in 4 KB pieces, the sync, the rename) | ms | about 0.4 s of writes at 5,000 tracks, with the sync and the rename |
| An add to a playlist (2026-12-09, the playlists' step 2b: its file read twice, once to find what is in it already and once to copy it, and written once through its tmp; at the picker's pick) | about 0.07-0.14 s into 50 lines, 0.15-0.25 s into 500 | about 1.1 s into a playlist near 5,000 lines |
| Its Undo (the file read once and written once through its tmp) | less than the add into the same file (read once, not twice) | about 0.8 s near the cap |
| A playlist's edit (2026-12-09, the playlists' step 2c: a Remove, a move up or down, or a rename, written at its tap: the file read once and written once through its tmp, its own bytes copied by offset, then the swap) | about 0.06-0.12 s at 50 lines (mostly the swap's fixed part: the opens, the sync, `replace()`'s questions), 0.12-0.2 s at 500 | about 0.85-1.0 s near 5,000 lines (the read about 0.33 s, the write about 0.45 s); a second tap made and lifted inside it isn't seen |
| Its Undo (a Remove's: the file read once and written once, its rows back by the library's paths; a rename's: as an add's Undo) | as the edit | about 0.9-1.0 s near the cap (a rename's about 0.8 s, as an add's Undo) |
| A delete, and its Undo (a rename aside, and back: the file isn't read) | about 20-40 ms; its Undo about 10-30 ms | the same |
| A listing's purge of a deleted playlist's file (each `<id>.del` but the one the Undo keeps, up to 4 a listing) | about 25-60 ms each, in that listing | the same |

If L2 measures more than 3 s for the queue, a binary fast path (track ids
saved with the index's build stamp, used when the stamp matches) can come
later; `queue.txt` stays the fallback. The totals above still count a
20k-line queue; the queue's cap (3.5) takes up to about 1.5 s off them,
kept as margin until L2 measures.

#### 3.2.6 As built (N5)

`lib/core/CardWalk` is 3.2.3's walk, host-tested (`test_card_walk`, on
the fake FAT trees of `test/support/FakeFat.h`), called since N10 by the
card worker (3.8: its FatFs lister is `storage/CardFat`). What the code decided
where 3.2.3 left room:

- **The lister** (`cardwalk::Lister`, 3.6's `IDirLister`): `openDir`,
  `next` and `closeDir` give each entry's name, size and FAT time, as
  `f_readdir`'s `FILINFO` does, one folder open at a time; `openFile`
  reads a file for its qfp. A missing `/music` is a card with no library;
  any other failed listing stops the walk, and nothing it gave counts.
- **The scratch is a stack.** A pass keeps the smallest keys after the
  last one used (a heap of offsets, the entries packed from the top), so
  a folder of any size comes in order through any scratch from 2.4 KB
  (`kMinScratch`: one 268-byte entry for each of the nine levels). Each
  level leaves room for the levels below it, and a folder's waiting
  subfolders take at most half of its pass's room. A big folder's digest
  is found in passes first and its files listed again only if it
  changed; one that is merged anyway (the first walk after a commit, or a
  folder D doesn't list) is digested and merged in the same passes.
  Measured on the host: a 3,000-file folder takes 3 passes in the
  device's 64 KB, as 3.2.3 said, and 25 in 8 KB.
- **The digest's bytes:** FNV-1a 64 over each audio and image file in
  name order (its name, a 0 byte, its size and FAT time as u32 LE), then
  the count of the other files (u32 LE). Device-internal.
- **D's rows** carry the status, the confirmation and the qfp the device
  read for the file at its size and time (the record's `qfp`, which 2.6.4
  lets the device fill). A later commit whose T has the same fingerprint
  for a doubtful file settles it without a read, so a PC that converts
  stamps unevenly costs 3.2.5's 2.7 min of checks once per card, not once
  per commit. A qfp read that fails leaves the file's row without T and
  says so in the walk's summary (`Summary::unsettled`): D doesn't take
  the walk's commit (3.3.7), so the next boot's walk is a first one and
  reads it again (2026-10-07 review: kept at the commit, the next walk
  found the row at the file's size and time and never asked T again).
- **Which folders D lists:** those with audio at or below them (a folder's
  row waits until audio turns up below it): FOLD's folders. A folder of
  images alone (a `Scans` folder) has no row; each walk lists it and
  writes nothing.
- **The skew's pairs** are every file T has a record for, covers included
  (2.3.4); a pair that isn't an audio file's doubt goes to the sink as a
  count-only doubt, so the recount past 256 distinct deltas is exact.
- **Covers:** a folder's best image is the lowest `imageRank()`, ties to
  the first by name (as `LibraryIndex` elects in canonical order). It is
  owned (2.14.3) when T has a record of its size at its path; the time
  isn't asked.
- **T** is streamed on the first walk after a commit (every file asked,
  one pass) and read through HIDX at the same commit (the changed files
  and the merged folders' covers only). A T that fails a check at its end
  fails the walk (`Error::Transfer`), to be run again without it. A T
  record UNREADABLE without FROM_API gives the file the row it would have
  without T (Pending: the scan reads it); a fresh one turns a Scanned row
  Software (U8).
- **N4's side** is two interfaces: `Known` (D's folders in pre-order with
  their digests, each folder's rows by name) and `Sink` (`walk.jnl`: the
  walk's rows and gones, the doubts read back after it, the settled rows,
  then the summary with the skew for DHDR; `abort()` drops a failed
  walk's output).
- **Memory and steps:** the walk is about 7 KB, a streamed T's walker
  3.9 KB and its 8 KB of buffers, the scratch 64 KB: PSRAM, never the
  worker's stack. A step lists one folder (or one pass of a big one),
  with the moves into and out of folders before it, which read nothing;
  or ends the walk (D's folders it didn't reach, T's end); or settles a
  few doubts with at most one qfp read. A card of F folders that fit
  takes F + 2 steps with no doubts. (2026-10-09: the moves were steps of
  their own, three a folder, and each was a hand-off on the device: 3.2.3.)

#### 3.2.7 As built (N8)

`lib/core/SectorCache` is 3.2.4's cache, host-tested (`test_sector_cache`,
`test_fat_model`), installed since N10 (`storage/SectorDisk`, 3.8). What
the code and the model decided:

- **The model.** ChaN's FatFs R0.15, the revision ESP-IDF 5.5.5 carries,
  is vendored for the host only in `test/support/fatfs` (U14: from
  elm-chan.org, `ffunicode.c` cut to its CP850 table), configured as the
  Core2's sdkconfig builds it: long names on the stack, UTF-8, code page
  850, no relative paths, no fast seek, a buffer per file, TRIM on. It runs
  on sparse RAM disks (`test/support/FatModel.h`), counting FatFs's
  `disk_read` calls (the stock SD driver's card reads: one CMD17 each) and
  what reaches the card through the cache. `tools/fatmodel.py` runs it on
  N11's card (tools/synthcard.py's plan, seed 1, or a tree it built: the
  same figures): 19,410 audio files to open, a `/music` of 1,659 entries
  in 104 sectors (the user's: 1,628 in 102), FAT32 with 32 KB clusters,
  everything created in the copy's order.
- **The research's counts hold.** FatFs reads exactly what metascan's
  model counts: at each level of the path the sectors up to the name's
  entry, plus a FAT sector for each cluster the scan crosses
  (`test_fat_model` checks it file for file on a 20k tree of
  `LibrarySynth`'s). On N11's card a lookup (an open, a stat, an opendir)
  is 58.0 card reads on average (p90 99, max 116; metascan: 56), 35-58 ms
  at the calibrated 0.6-1.0 ms a read. The probes L0 opens, at entries 1,
  353 and 703 of `/music`, read 4, 55 and 108. 3.2.3's walk reads 150,742
  sectors (90-151 s; today's nested walk 153,241; metascan: about 148,000
  and 89-148 s).
- **256 sectors, not 128** (128 KB; the block with its links and its hash
  is 135,168 B). Each lookup scans `/music` from its first sector, so an
  LRU smaller than `/music` evicts, at each lookup, what the next one
  needs. Card reads, warm (the first 2,000 opens left out) or from a mount:

| Cache | A random open: mean, p99 | 3.2.3's walk | The scan's opens and 4 KB heads, per file |
|---|---|---|---|
| none | 58.0, 109 | 150,742 (90-151 s) | 59.4 |
| 64 sectors | 41.7, 108 | 105,599 (65-107 s) | 40.8 |
| 128 sectors | 4.8, 27 | 7,355 (9.4-12.4 s) | 1.75 |
| 256 sectors | 3.5, 8 | 7,276 (9.4-12.3 s) | 1.75 |

  The knee is `/music`'s own size: 96 sectors give 18.6 a random open, 112
  give 7.1, 160 give 3.9. The user's `/music` sits just under 128's knee,
  and grows a sector for about every 7 artists; 256 moves the knee to
  about 1,500 artists for 64 KB more (3.5). What a random open still reads
  at 256 is its artist's and album's own folder sectors, about 3; a walk
  or a scan reads each folder's sectors about once (3.2.3 said 9-11 s for
  the walk; the model says 9.4-12.3 s at 35 µs a hit). The times are the
  research's per-read figures; L0 measures them. (MEASURED on 6c2a928,
  2026-10-09: `glw`'s CardWalk over FatFs, cached, 7,282 card reads, as
  the model says, in 13.9 s: about 5 s of card reads and 9 s of FatFs's
  own work on about 174,000 cached lookups, some 68 a folder, every
  folder opened by its whole path from the root, `FF_FS_RPATH` 0. 35 µs a
  hit was low; relative paths need a framework rebuild.)
- **What it keeps.** Single-sector reads (FatFs's folders and FAT, a
  file's partial sector) are kept, least recently used out first; a read
  of more than one sector goes to the card in one call and changes
  nothing; a failed read keeps and evicts nothing. A write goes to the card
  first; each cached sector it covers then takes the written bytes, or is
  dropped if the write failed (3.2.4 said "invalidate": refreshing keeps
  the folder and FAT sectors that a journal's appends rewrite, and equals
  a drop and a read back). A write never adds a sector. `invalidate()`
  serves a TRIM (FatFs trims freed clusters, `FF_USE_TRIM`), `clear()` a
  mount.
- **The checks.** `test_sector_cache` drives random reads, writes, writes
  that fail part way, failed reads, invalidations and clears against a
  reference LRU and the device's bytes, for 1 to 64 sectors: the same
  sectors in the same order after every step, the device asked exactly at
  the reference's misses, every byte the card's. `test_fat_model` runs the
  same random file work (folders, writes in random chunks and past the
  end, reads, deletes, moves, truncations, listings, remounts, the cache
  dropped behind FatFs's back) through FatFs on two RAM disks, one behind
  a 24-sector cache and then a 4,096-sector one: the same results, the
  same bytes and the same card image. Its TRIMs scramble their sectors and
  its allocation is sent back to the freed clusters, so a cache that kept
  a trimmed sector fails it (checked by breaking the wrapper's TRIM).
- **For N10's wrapper:** `clear()` at every mount, before
  `ff_diskio_register`; `CTRL_TRIM` calls `invalidate()` and then the SD
  driver; anything that writes the card around FatFs must invalidate too
  (nothing does today: `SD.writeRAW` isn't used). FatFs's volume lock
  serialises the cache (one volume). A lookup is one `f_open`, `f_stat` or
  `f_opendir`; how many an Arduino `File` open makes through the VFS is
  L0's to count.

### 3.3 The scanner

#### 3.3.1 Which files it reads

An audio file is scanned only when all three hold:

1. no T record matches it (2.9 rule 1, after the walk's confirmations),
   or the one that matches is UNREADABLE without FROM_API;
2. no D record of the same size and time, the current parser version and
   the current rescan epoch;
3. it isn't marked Unreadable at the same size and time (a failed parse
   isn't retried until the file changes or the listener asks).

Images and other files are never parsed; folder cover facts come from the
walk.

**Per file** (metascan section 5.1-5.2): an open, 1-3 reads of 4 KB, a
close: 10-60 ms. `TagScan` reads through a FatFs `Source` (`f_lseek` +
`f_read`); its 4 KB buffer and its record (about 6 KB at the limits of
2.3.6: eight single values of 255 bytes and four lists of 1,023, each
with its NUL) are in PSRAM, and so is the `FIL`. In this build a `FIL`
is about 4.1 KB, since it embeds a sector buffer (`FF_MAX_SS` is 4096 through
`CONFIG_WL_SECTOR_SIZE`, `FF_FS_TINY` 0 for the per-file cache, no
`CONFIG_FATFS_USE_DYN_BUFFERS`): on the worker's 7.5 KB stack it would leave
about 0.5 KB over a file's read (about 3.0 KB of frames, N11's card) and
overflow at the SD driver's log line. One `FIL` per worker is allocated once and
reused, for the scan and the qfp checks alike. (Today's Thumbs worker
opens through POSIX `open()`, whose VFS allocates the `FIL` with PSRAM
preferred.) Durations come from the existing helpers
(`progress::mp3HeaderDurationMs` with the LAME trim, `flacDurationMs`;
Opus from the last granule). Pictures are located, never decoded or
kept (inside a v2.2/2.3 tag under tag-level unsynchronisation a
picture's bytes are read through, the only way to find the frame after
it: 3.3.8). The reading rules are part 5's.

#### 3.3.2 `tags.bin`, the journals, compaction, resume

| Item | Rule |
|---|---|
| **`/.player/tags.bin`** | MPTG source 1 (2.6), in canonical order, one record per audio file the last walk saw, plus device-private sections (their layout is the device's own): `DSTA`, a status per record (**Software**: a T record confirmed at the current commit, the row carrying size and time only; **Scanned**: a full record; **Pending**; **Unreadable**), with a bit for "confirmed by qfp", and in its own header the number of rows that aren't Software and of the folders on their paths (the builder sizes the index from them when T lists: 3.4.4); `DFLD`, per folder: the digest and the cover facts; `DHDR`: the commit the last walk compared against, T's skew, the rescan epoch. Size at 20k: about 2.3 MB if every file is Software, about 4.1 MB if every file is Scanned (HIDX included). |
| **`tags.jnl`** | Chunks: a magic, a sequence, the headerCrc of the `tags.bin` it extends, a count, the records **sorted into canonical order** before the append, a CRC-32. One chunk every 100 files or 5 s: 15-20 ms per append (MEASURED for small writes). A torn last chunk fails its CRC and is dropped; a chunk for another `tags.bin` was already merged and is dropped. So the journal is a sequence of sorted runs, about 30 at 512 KB. |
| **`walk.jnl`** | The last walk's changes, at most two sorted runs (3.2.3). |
| **Compaction** | When `tags.jnl` reaches 512 KB (about 3,500 records), at a scan's end, and before any build: a **streaming k-way merge** into `tags.tmp` of `tags.bin`, `walk.jnl`'s runs and `tags.jnl`'s chunks, each run read through a 1 KB buffer (about 40-50 KB of PSRAM in all, nothing read whole); a path in several runs takes the newest (a later chunk over an earlier one, the scan's over the walk's over `tags.bin`'s, as before). A full 20k scan compacts about 6 times: about 12-24 s of writes at 0.5-1 MB/s, in the background (ESTIMATED). As built (3.3.7): 8 times at 20k; the 2026-10-09 device run measured 94 s a compaction (every card write a single sector, read first, every read a single sector), about 12-16 s each since with the screen dark (whole-sector card commands; 3.3.7). |
| **Atomicity** | Write `tags.tmp`, `f_sync`, remove `tags.bin`, rename, remove the journals. At boot, no `tags.bin` and a valid `tags.tmp` means rename it; a journal whose base doesn't match is dropped. |
| **Resume** | The to-do list is never saved: it is D's Pending entries minus the paths in `tags.jnl` (a hash set in PSRAM, at most 512 KB of journal). After a power-off at most the last unflushed chunk (100 files or 5 s) is read again. |
| **Rescan** | The parser version and the rescan epoch are in D's header. A firmware with a new parser version, or a Rescan, turns older Scanned records back into Pending in the background; the index stays usable meanwhile. |

#### 3.3.3 Priority

0. **Covers come first:** they are on screen, and Thumbs' rule today is
   that the rows on screen come first.
1. **The playing track, if Pending:** scanned at once (10-60 ms). Its tags
   reach Now Playing through a one-slot overlay in `TrackCatalog` until
   the next build (metascan's early value).
2. **The queue:** the next 3 entries, then the next 200.
3. **What the Library tab shows:** a hint from `LibraryPage` (the album or
   folder open).
4. **Everything else**, in D's canonical order.

**New files the walk finds** aren't in the index, so they can't be
queued or browsed until a build. If the walk adds 200 files or more, or
the scan's estimate is over 60 s, the builder runs once right after the
walk (the new files appear with path names), and again at the scan's
end (part 7, U11: decided so).

#### 3.3.4 Yielding (a portable `ScanScheduler`, host-tested like `test_idle_policy`)

**One card worker, shared with the thumbnails.** It generalises Thumbs'
worker: core 1, always below the decoder's 2; a 7.5 KB internal stack that
exists only while there is work, gone 3 s after the last step. A step is
one file, or one folder of the walk. Its jobs run one at a time, so a
build, a compaction and a scan never overlap (3.4.2).

**Its priority, per job.** The SD driver's reads busy-wait the CPU
(`sd_diskio.cpp` to `SPIClass::transferBytes`, polled), so a step at the
loop's priority 1 time-slices with the loop for its whole length, and
back-to-back steps would halve the loop's share for minutes. So:

- **priority 0** for the walk, the scan and the compaction (and, until
  2026-10-13, MPDJ v1's DJNB check: gone, 3.4.2): they run in the time
  the loop and the decoder leave, and the loop preempts them whenever it
  is ready;
- **priority 1** only for a cover job whose row is on screen (Thumbs'
  rule today), and for the update step's build, which the listener is
  waiting for (3.4.2);
- a loop that never blocks would stall priority-0 work; L3 measures the
  scan's rate on the Dance page and Now Playing, and L3 and L5 record
  the loop's `pass_max` during a scan.

**Before each step, in order:**

1. A cover job is waiting: do it first.
2. A list is moving: start nothing.
3. The PCM ring is below 50%: wait.
4. An underrun since the last step: back off 30 s.
5. The track-change window, from the decoder's end of file on track N
   (it then opens N+1 into the same ring, which holds up to 1.49 s;
   GAPLESS.md section 2.1) until 2 s into N+1: wait.
6. A seek, and the 2 s after it: wait.
7. A Bluetooth pairing or link setup (`pairingUnderWay()`): wait.

**Cost** (ESTIMATED; L3 measures): a full 20k scan takes 2.5-2.9 min idle
with the cache, 3-6 min while playing (14-23 min idle without the cache).

**As built (2026-10-09):** a step is still one file or one folder, but the
worker takes a slice of them a hand-off (3.3.9), and two jobs run level
with the loop when nothing holds them: the walk's slices, and the scan's
while the screen is dark. One file a hand-off at priority 0 held the scan
to a loop pass a file: at least 7 min for 20k files with the screen
dark, against the cost above. With 60 ms slices at priority 1 in the
dark it is about 2.6-3.0 min idle (ESTIMATED at 7.5-8.7 ms a file); lit,
at priority 0, about twice that, as before (the loop draws then). Since
the r3 fixes (the fixes after 2026-10-09's third L1-L5 run on the
device, on 6c2a928: "r3" from here on; 3.3.7) a compaction and the
update step's save run level with the loop too while the screen is dark
(3.3.9): at 0 the run measured a compaction about 1.75x its modelled
card time (no compaction ran at 1 on the device: the share of that
excess that is the merge's own CPU is unmeasured, 3.3.7) and the save
2-4.5x its time on the loop at the boot (priority 1).

**Risk:** the worker's stack (7.5 KB; 6 KB until 3.8's device check, the
figures here its) is held for the whole scan, and
Bluetooth mode has the least internal RAM. Nothing large lives on it:
the `FIL`, `DIR` and `FILINFO` are in PSRAM (3.2.3, 3.3.1), and what
remains is TagScan's about 1 KB, FatFs's 512 B long-name buffer and the
call frames. L3 measures the stack's high-water mark and the lowest
internal free during a scan in Bluetooth mode (N11's card on df92c01:
3,140 B least left). The deepest of its jobs is a compaction's reopen
of D under its folders, ESTIMATED about 5.0 KB with the SD driver's log
line on top, about 1.1 KB left (the 2026-10-09 review: about 0.6 KB
before `Container::open()`'s frame went from 672 B to 160 B; 3.8).
MEASURED on the 2026-10-09 run: a compaction alone 3,916 B used (2,228 B
left); the update step's build went deeper, 5,360 B (784 B left), its
views' `std::sort` at libstdc++'s depth limit; since `idsort` the build
is about 3.3-3.6 KB (ESTIMATED), and the compaction is the deepest again
(3.9).

#### 3.3.5 Battery and power (the user's choice: on battery, while playing)

- **Cost:** about 1% of a 390 mAh charge for a full 20k scan with the
  cache (ESTIMATED, metascan section 6.4).
- **Low battery:** pause below 10% when not charging; resume on USB or
  above 15% (part 7, U13: decided, 10%).
- **No idle-off blocker for scanning.** On USB the idle power-off is
  already blocked (`IdlePolicy`'s `Usb`); on battery a power-off just
  interrupts the scan and the journal resumes it. The shutdown path
  flushes the scanner's buffered chunk next to the queue.
- **A new blocker, `LibraryWrite`**, next to `QueueWrite` in
  `IdlePolicy::Blocker`: it holds while a build saves `library.idx` or a
  compaction renames, so the power never goes mid-rename. It lasts
  seconds. (As built, it holds for the whole update step and the whole
  compaction: 3.3.9.)

#### 3.3.6 Progress, Rescan, the console

- **The Library tab:** one status line while active ("Checking the
  card…", "Reading tags 1,234 / 19,410", "Updating library…", "The last
  transfer didn't finish"), redrawn at 1-2 Hz (at 10 Hz the redraw cost
  5%, MEASURED).
- **Toasts:** at the start ("Found 12 new tracks") and the end ("Library
  updated").
- **The settings (Output) tab, a Library row:** the track count; how many
  have tags from the transfer, read here, or none; **Rescan tags** (the
  device's own records only; transfer records are refreshed by the next
  transfer). (Built in N12, 3.9: "Library: 19,410 tracks" over "18,000
  from the transfer, 1,400 read here, 10 without tags", shorter forms
  when that doesn't fit, a Rescan pill that asks first.)
- **The console:** `g` (today's report plus the scan state), `gs` (the
  scan's status), `gr` (rescan tags), `gr!` (rescan everything, transfer
  files included, as a diagnostic), `gt</music/...>` (one file's records
  from both sources and the winner; T's mood tail and the index's mood
  word too), `gw` (walk now), `gb` (build now), `gv` (Verify: qfp of
  every software-owned file against T), `gm` (the mood words: the block
  and the tracks with one) and `gm<hex>` (the tracks and albums a mood
  filter lets through: 3.4.3, 3.7). `g0` stays "walk and rebuild".
- **Texts:** the placeholders in `lib/core/UiText.h` and the empty state
  ("Put folders in /music/Artist/Album/") are reworded: tags are read now.

#### 3.3.7 As built (N4)

`lib/core/TagStore` is 3.3.2's store, host-tested (`test_tag_store`)
through a file interface of its own (`tagstore::Fs`: FatFs on the device,
N10's glue), called since N10 (3.8): the boot opens it, the scan writes
through it, the card worker compacts it, a build reads it. N5's walk reads and writes it through
`lib/core/TagStoreWalk` (`KnownD`, D as `cardwalk::Known`; `WalkSink`,
walk.jnl as `cardwalk::Sink`; `test_tag_store_walk` runs the real walk on
fake FAT trees into it). What the code decided where 3.3.2 left room:

- **D's sections**, after HIDX and not REQUIRED (N1's reader skips them):
  `DSTA`, a 16-byte header (the records; the rows that aren't Software and
  the FOLD entries on their paths, 3.4.4's `ownCounts()`) and a byte per
  record (`LibraryBuilder::Status` in bits 0-1, "confirmed by qfp" in bit
  2); `DFLD`, an 8-byte header and per FOLD entry N5's folder row (its
  digest; its best cover's name, rank, size, time and ownership; its
  counts of audio, images and other files: 31 bytes and the name); `DHDR`,
  48 bytes (a version, the commit the walk compared against, T's skew, the
  rescan epoch). A Software or Pending row's record holds the size, the
  FAT time and the qfp the walk read (2.6.4 lets the device fill qfp; N5
  saves it so a confirmation is paid once); an Unreadable one the
  UNREADABLE flag. FOLD lists the folders with audio at or below them, as
  N5 does. The rest is the contract's MPTG: what a compaction writes is
  byte for byte what N1's writer makes of the same rows (a test).
- **One parser and one epoch per D:** the header's parserVersion and
  DHDR's epoch are its readings'. A compaction under another parser, or a
  Rescan (`compact(true)`, the next epoch), turns Scanned and Unreadable
  rows Pending (their size, time and qfp kept), and so do chunks read
  under another.
- **`tags.jnl`:** a chunk is a 32-byte header (magic `MPJC`, the sequence
  from 1, D's headerCrc, the count, the payload's length, the parser, the
  rules, the epoch), the records sorted into canonical order (a path
  added twice keeps its last), and a CRC-32. Boot checks each chunk whole
  (its CRC, its order, each run's shape) up to the first that fails; the
  next append cuts the tail off there. A journal whose first chunk names
  another D was merged already, and the next append replaces it.
- **`walk.jnl`** is the target of N5's `cardwalk::Sink`: a 64-byte header
  (magic `MPWJ`, D's headerCrc, the commit, and `tags.jnl`'s last
  sequence when the walk began), then CRC'd blocks of File, Gone, Doubt,
  Folder and FolderGone entries, each run closed by an End block with T's
  skew. Run 1 is the walk's rows and its doubts, read back after it; run 2
  its settled rows. Each kind keeps its own order (files and gones
  canonical, folders in pre-order, doubts canonical), the kinds
  interleaved as the walk gives them. A doubt changes no row: the walk
  gives the doubtful file's row without T first. Run 1 without its End is
  dropped (the card is walked again); run 2 without its End leaves run 1's
  rows (the doubtful files without T). DHDR takes the walk's commit and
  skew from a whole walk whose doubts were all settled. A walk that
  leaves one unsettled (run 1 alone with a doubt in it, or a qfp read
  that failed, which run 2's End says) leaves DHDR unwalked, so the next
  boot's walk is a first one: it merges every folder against T and
  settles the doubts again. (2026-10-07 review: such a walk at the same
  commit used to leave DHDR at that commit; the next walk was then one at
  the same commit, which found the doubtful files' rows at their sizes
  and times and their folders' digests D's, and never asked T again until
  the next transfer.) An unchanged card's walk writes
  nothing; a failed one is removed (`abort()`). `WalkSink` closes run 1
  when the walk reads its doubts back; the walk's skew comes with its
  summary, in run 2's End.
- **Which row wins:** per path, the newest in time: D, the chunks older
  than the walk (by the header's sequence), run 1, run 2, the newer
  chunks. A walk's row keeps a reading made at the same size and time
  (unless T now covers the file), and a qfp of that size and time. So the
  scan may run before and after a walk with no compaction between them,
  and a card changed on a PC is seen by the next boot's walk over the
  chunks the last session left. `TagStore::View` reads this merged view
  without writing (the scan's to-do: its Pending rows in canonical order),
  in the compaction's memory.
- **The compaction is two passes** over its inputs: the first counts each
  section (and writes HIDX's pairs to `hidx.tmp`), the second writes each
  at its place, a 4 KB buffer per section (512 B before the r3 fixes);
  then HIDX is sorted in passes over `hidx.tmp` in the memory the merge
  gave back (6 passes at 20k; 8 with 512 B buffers), then DHDR, the
  directory and the header, a sync, and 2.12.6's rename. Its memory is
  fixed by its config: 115,372 bytes at the defaults (32 chunks; 1 KB run
  buffers, an 8 KB buffer for D's walker, 4 KB section buffers; 66,220
  with 2026-10-08's 512 B, 4 KB and 512 B), the same with 32 chunks of
  records at 2.3.6's limits as with 96 chunks (MEASURED on the host). `albumValues`
  and `artistValues` are exact to 128 values, then a linear-counting
  estimate (they only pre-size). D failing its checks partway through the
  first pass (its own fault, not a read the card failed: 3.2.2) is left out
  (3.4.1): the journals alone make the new D, its
  DHDR unwalked, and the next walk compares the whole card.
- **The journal's limits:** 512 KB or 32 chunks asks for a compaction
  (`wantsCompaction()`, also when D was read by another parser), and
  `append()` refuses a 33rd chunk, so the memory holds. A journal of more
  (another firmware's) has the rest dropped by the compaction; their files
  stay Pending and the scan reads them again.
- **2.12.6, extended:** twins are `tags.xl1` to `tags.xl9`; repeated cuts
  without a disk check take the next free name, and with all nine taken
  the file isn't replaced until a disk check frees them. `settle()`,
  `prepareTmp()`, `replace()` and `collectTwins()` take any file's names,
  so `library.idx`, `queue.txt` and `device.txt` can use them
  (`library.idx` and `device.txt` do since N10; `LibraryUpdate`, N12).
- **`tags.tmp` alone, checked** (`TagStore::open()`, `DeviceCheck`): the
  check walks it as a reader does, through `Config::deviceBuffer` (8 KB
  since the r3 fixes: about 12.9 KB with the reader), or through the
  walker's least (`DeviceReader::kMinScratch`, about 5.3 KB in all) when
  that block can't be had; with neither it gives no verdict
  (`TmpCheck::Verdict::Unknown`): `settle()` keeps the tmp
  (`Settle::Kept`), D is absent for the session, `tmpKept()` says so (the
  boot's `[lib] the card: ...` line and the remount's end `; tags.tmp
  KEPT: ...`), and `compact()` refuses, since its `prepareTmp()` would
  remove it; the next `open()` checks it again. Before the r3 review a
  refused block removed a whole `tags.tmp`, D lost and the whole card
  read again (`test_tag_store`'s
  `test_a_failed_check_allocation_keeps_a_whole_tmp`). `library.tmp`'s
  check (a load) still counts no memory as torn: `library.idx` is a
  cache the records rebuild.
- **The builder's inputs** (3.4.4): `BuilderRows` (DSTA, its CRC checked
  first: N2's walker doesn't know the section) and `BuilderFacts` (DFLD
  through a folder cursor) are `LibraryBuilder::DeviceRows` and
  `FolderFactsSource`.
- **Proven on the host** (a fake card whose rename is two directory
  writes and that records any cluster chain freed while another entry
  uses it): a session of walks, scans, compactions and a Rescan, cut at
  each of its 192 steps (every write, sync and remove, both directory
  writes of each rename) and booted three ways (every step before the cut
  on the card; the unsynced writes lost; the cut write half done). Each of
  the 576 boots finds the state before the step that was cut or after it
  (or, inside a walk, run 1 alone), reads it whole, and the rest of the
  session reaches the same end; 2,677 boots whose recovery was cut again
  do too; no cut frees a chain another entry uses, and the 9 cuts that
  left `tags.bin` and `tags.tmp` on one chain made twins. Through N5's
  walk: a first walk after a transfer whose stamps a PC shifted an hour
  (every file doubtful, settled by the skew) and its compaction, cut at
  each of their 41 steps and booted the three ways: the 123 boots (24 of
  them with run 1 alone) each find the card's files at their sizes and
  times, and the next boot's walk and compaction make the D the uncut
  ones made. And a walk at the same commit whose doubt (a time a PC
  rewrote, the bytes the same) its qfp settles, cut at each of its 42
  steps and booted the three ways (126 boots, 24 with run 1 alone), or
  with that read failing: the next boot's walk settles the file as T's,
  confirmed, and DHDR at the commit. After each cut every file is closed
  (an ASan run found `walk.jnl` left open when the cut failed its header's
  write; the fake now counts open files).
- **Measured (host) at 20k** (the user's shape, every file scanned, 100 a
  chunk): D of Pending rows 2.51 MB, of full records 3.84 MB (3.3.2 said
  about 4.1). The scan compacts 8 times: 71.0 MB read and 28.0 MB written
  in all, the last compaction 10.0 MB read (D twice, the journal twice,
  HIDX's passes) and 4.1 MB written. At 1.2-1.7 MB/s to read and 0.5-1
  MB/s to write that is about 10-16 s for the last compaction and 1.2-1.9
  min over a full scan (ESTIMATED), more than 3.3.2's 12-24 s since every
  compaction reads D twice. Levers if L3 finds it slow: a bigger journal
  (fewer compactions), HIDX's sort in more memory.
- **What the card was asked (the 2026-10-09 device run, the r3 fixes).**
  The estimate above counted megabytes; the card's cost is its commands.
  On N11's card the compactions took 94 s each on average (107 s the
  longest; 7 in a scan's clean session): the cache's counters say every
  card write in them was a single sector (88,576 writes for 88,576
  sectors) and every read too (207,769). The sections' 512 B buffers
  flushed at 8-aligned offsets, six of them into one open file: each
  flush a partial sector at both ends, which FatFs reads, patches in its
  one-sector `FIL` buffer and writes alone; every refill of a 512 B or 1 KB
  read buffer (`cc::Stream`) a partial sector at each end too, through the
  same buffer, evicted by the other streams on the file. And the worker
  ran them at priority 0 (about 1.75x their modelled card time: 3.3.9;
  some of it may be the merge's own CPU). The fixes, each the same
  bytes on the card (D byte for byte, `test_card_io`):
  - a section's buffer (`Cursor`) ends on the file's 4 KB boundaries (a
    sector's with a buffer under 4 KB, none under 512 B): every flush
    but a section's first and last is whole sectors from a boundary,
    which FatFs writes straight from the buffer, 8 at a time;
  - `cc::Stream` refills whole sectors from the sector boundary at or
    before its next byte (a buffer of 1 KB or more: it may read up to
    511 B before its range, never past it), one card command each;
  - the buffers 4 KB a section, 1 KB a run, 8 KB for D's walker (2 KB a
    stream): about 115 KB of PSRAM for the compaction, given back before
    the update step's build (3.5);
  - the firmware's `FatFile` cuts a long write into 4 KB pieces that end
    on the file's 4 KB boundaries (`tagstore::writePiece()`), so
    `library.idx`'s save (a header, then 4 KB blocks) writes 8 sectors a
    command too (3.4.2);
  - a compaction and the save level with the loop while the screen is
    dark (3.3.9).

  `test_card_io` counts the commands on the host FatFs model (3.2.7's,
  with the sector cache and the firmware's wrapper, a 32 GB card with
  16 KB clusters, a `FatFile` like the firmware's) for a 20k scan's 8
  compactions, as the firmware's jobs write them:

  | The last compaction (D 3.75 MB) | Before (6c2a928) | The r3 fixes (062bd1f) | Now (B4, below) |
  |---|---|---|---|
  | Card writes | 13,825, all of one sector | 1,080 (105 of one sector, the rest 8) | the same |
  | Reads past the cache | 26,110, all of one sector | 7,036 (210 of one sector; 17,832 sectors) | 5,902 (210 of one sector; 16,924 sectors) |
  | HIDX's passes | 8 | 6 | 4 |
  | Syncs | 3 | 3 | 3 |
  | The 8 compactions | 91,905 writes, all of one sector; 18,810-26,110 reads each, all of one sector | 7,527 writes (810 of one sector); 50,474 reads (1,469 of one sector; 123,037 sectors) | the same writes; 42,991 reads (1,469 of one sector; 118,951 sectors) |
  | A Rescan's (no chunks, D 2.46 MB) | | 9,002 reads (25,531 sectors), 757 writes, HIDX 15 passes | 5,996 reads (21,899 sectors), 757 writes, HIDX 7 passes |

  (The "before" column is the r3 investigation's host model of 6c2a928's
  code: the same FatFs, cache and card. It matches the device's own
  counters within 5-15%.)

  At the run's own per-command costs (a read 0.32 ms and 0.41 ms a sector,
  fitted from the build's counters; a single-sector write about 2.8 ms
  and an 8-sector one 1.8-3.4 ms, bracketed from the boot's save) the
  last compaction is about 12-13 s of card time, about 12-16 s with the
  screen dark (priority 1) and 20-28 s lit (0); the 8 of a 20k scan about
  1.4-1.6 min dark against about 12.5 min on 6c2a928 (ESTIMATED; L3.7
  measures). The dark figure counts 6c2a928's whole excess over its card
  time (0.75x) as the priority's, and no compaction ran at priority 1 on
  the device: the merge's own CPU (its two passes, HIDX's sort, FatFs's
  cached lookups) is unmeasured, and a higher priority doesn't shrink
  it. If it is a real share, a dark compaction takes up to about 20 s;
  L3.7 times one dark against `gc`'s counters, which give its card
  time. No card write is over 8 sectors: the decoder waits for
  FatFs's lock one 4 KB piece at most, as before.

- **MEASURED on N11's card (062bd1f, 2026-10-09, run 4), and what
  remains (B4).** After a restart mid-Rescan, the scan's six compactions
  (five of 32 chunks, one of 1) took 22.5 s on average, 25.1 s the
  longest, the screen dark the whole time (priority 1) and nothing
  playing; the Rescan's own (no chunks) 20.8 s; the soak's, under `gc2`'s
  verify, 29.5 s mean and 43.9 s at most. Not the priority, then (these
  ran at 1), and not the card alone. `gc`'s counters around the Rescan's
  agree with the host model's count for it (748 card writes against the
  model's 757; the reads in that window also hold `gs`'s 12 s check of D
  through the VFS), and at the per-command costs above the model's
  counts make a 32-chunk compaction at 20k about 8 s of card reads (D
  twice, about three quarters of them; the journal's 32 runs; HIDX's
  passes about 1.2 s) and 2-3 s of writes: about 10-11.5 s of card time,
  half of the 22.5 s. The rest is the merge's own work on core 1, its
  two passes alike (the host's clock: 47% each, the sort 6%; the k-way
  merge compares every input's head for each of D's 19,410 rows, 34
  inputs at 32 chunks, in both passes; D's checks and the output's
  CRCs; the distinct values' hashes), which 3.3.7's 10-16 s didn't
  count. The safe, clear part is fixed: HIDX's sort now has the buffers
  the second pass left idle besides the arena (one run, 29 KB more at
  the defaults, no new memory) and reads `hidx.tmp` 4 KB at a time, 8
  sectors a command (`TagStore::kSortRead`): at 20k 4 passes, not 5-6,
  for a 32-chunk compaction (about 1,000 card reads fewer, about 0.5 s);
  7, not 15, for one with no chunks or few, whose arena is the merge's
  small one (a Rescan's, the walk's merge, the update step's own before
  its build: about 3,000 reads and 3,600 sectors fewer, about 2.5 s),
  D byte for byte the same (`test_card_io`). The merge's CPU is the next
  lever (a tournament over the inputs' heads instead of a scan of all of
  them, one pass instead of two), not taken blind: each compaction now
  logs where its time went, `[card] the compaction's time: T s (the step
  S s, priority P): the first pass a s, the second b s, HIDX's sort c s
  (N passes); the card meanwhile R reads (K sectors) in X s, W writes`
  (`TagStore::Config::nowUs`, `sectordisk::stats()`; the decoder's reads
  count too while a track plays), so the next run splits it. The new
  expectation at 20k: a 32-chunk compaction about 20-25 s dark (22.5 s
  measured, less the sort's 0.5 s), about 25-40 s lit (priority 0,
  ESTIMATED: the measured dark figure over the lit share); one with no
  chunks about 17-20 s dark; the 8 of a fresh scan about 2.7-3.3 min
  dark.

#### 3.3.8 As built (N6)

`lib/core/TagScan` is 3.3.1's reader, with part 5's small rules as pure
functions in `lib/core/TagRules`, host-tested (`test_tag_scan`), run since
N10 by the card worker through a FatFs `Source` (3.8). What the code decided where 3.3.1 and part 5 left room:

- **The reference** is mStream's reader: lofty 0.25 in relaxed mode
  behind mStream's ID3v2 repair pass, then mStream's selection rules and
  part 5. `tools/tagref` (Rust, lofty 0.25.1) reads the corpus that way
  into `expected.json`. Since the first value of a field wins, the
  device models the order of lofty's frame and item lists (its swap
  removals included), not only their contents. Where lofty fails the
  whole file, the reference record is UNREADABLE and the device reads
  the file itself (2.9). The known differences, all rare, are listed in
  `TagScan.h` and the corpus's README.
- **The read budget.** The tags are walked within 512 KB and 160 reads
  of the source; what follows the walk (the audio's first frame, the
  tail, the length, the values located) has a reserve on top (128 KB, 48
  reads). A walk the budget stops still ends in a record:
  `Result::Partial`, the fields found before the stop, never UNREADABLE
  (which 3.3.1's rule 3 would keep until the file changed). A Partial
  record is the device's reading (Scanned: N7 keeps it so, and counts it
  in the scan's log); a parser version that reads further reads it again. Two
  walks read more than headers: a v2.2/2.3 tag under tag-level
  unsynchronisation is read through (a frame's size counts its bytes
  resynchronised, so the next frame is found no other way; lofty reads
  the whole tag too), its bytes on top of the budget up to 8 MB, in
  sequential reads of the buffer (a 2 MB cover there is about 500 reads
  of 4 KB); and the page headers of an Opus comment packet past a
  picture are probes that count their bytes but not as reads (a 9 MB
  picture is about 190 pages of 64 KB). (2026-10-07 review: before, a
  cover past about 500 KB behind tag-level unsynchronisation made the
  file UNREADABLE, and an Opus picture past about 7.5 MB left a record
  with no fields and no length, as Ok.)
- **The tables** have room for 96 frames or comments a field may take.
  A v2.2 or v2.4 tag keeps no entry for a frame no field comes from
  (only v2.3's date removal reads such frames' places); a v2.3 tag gives
  such entries up for frames a field comes from; a full Vorbis table
  lets go of the comments that can't change the record (an empty value,
  a later value of a single field, a list's repeats and its values from
  the 18th distinct one, a number's later items). Before, 96 TXXX frames
  or 96 artists in front of the title hid the title.
- **An MP3's length** is read from the first frame lofty's rule finds
  (its Xing/Info, VBRI or LAME fields: `progress::mp3FrameDurationMs()`,
  no search of its own), in a 512-byte window, so it is the same
  whatever the buffer; else the bitrate over the audio.
- **Memory and stack:** the Scanner is about 10 KB (PSRAM), a scan about
  1 KB of stack; every read goes through one caller buffer (4 KB the
  design's, any from 512 bytes). `kParserVersion` is 1: no device has
  written a record yet.
- **Proven on the host** (`test_tag_scan`): the corpus (86 audio files:
  the crafted edges, and files past the tables' 96 entries) field for field
  against `expected.json`, the length within 100 ms, at nine buffer sizes
  from 512 bytes to 64 KB (sizes that aren't multiples of 512 included);
  every picture anchor read back to its image by an independent reader
  of each picCoding; generated files past the corpus's sizes (a 700 KB
  and a 2 MB cover behind v2.3 tag-level unsynchronisation, 1 MB behind
  v2.2's, a 9 MB Opus picture with its comments before or after it) read
  whole; a budget stop Partial with what was found (every corpus file
  under four tight budgets: Ok only with the whole scan's record); an
  MP3 whose second frame TrackProgress's own search would refuse: one
  length at every buffer; truncation at every byte; 10,320 mutated
  copies of the corpus files and 450 generated files (ID3v2.2-2.4 tags of up to 150 frames,
  FLAC and Opus with up to 300 comments, Opus pictures over pages of 16
  to 255 segments), each with its invariants, at two buffers, and under
  a random tight budget. A random differential (`tag_corpus.py --random
  N --out DIR`, `tagref --dir DIR`, then the reader over the same files
  in a scratch harness), 8,431 files at five buffer sizes, agrees with
  the reference on every file lofty reads; it found two differences,
  fixed and in the corpus: a TDRC whose text passed the value's buffer
  lost its year (`long_tdrc.mp3`), and an APE item's values after one
  past 255 bytes were lost (`ape_long_value.mp3`). Under ASan and UBSan
  (a Linux container, not the native environment): `test_tag_scan` and
  120,000 scans of a structured fuzzer of generated tags, clean.

#### 3.3.9 As built (N7)

`lib/core/ScanScheduler` is 3.3.3-3.3.5's scheduler, host-tested
(`test_scan_scheduler`), run since N10 by the card worker's loop side
(`app/CardTasks`, 3.8); N12's `LibraryUpdate` asks it for the build and the
save, and holds the rest from its fence to the save's end (3.9).
`IdlePolicy` has
the `LibraryWrite` blocker (`test_idle_policy`). (The "DJNB check" below,
MPDJ v1's whole-file check, was a job of ScanScheduler's until
2026-10-13, when it went with the AutoDJ engine's first commit: 3.4.2.
This section tells it as it was built.) What the code decided
where 3.3.3-3.3.5 left room:

- **The loop decides, the worker steps.** `update()` runs every loop
  pass, where its inputs are, and names the one step the worker may take
  now and at what priority, or why it waits. The worker takes only what it
  is handed, one step at a time (a cover; the build; the save; a folder of
  the walk, or a pass of a big one; a compaction; a file of the scan; the
  DJNB check), so no two jobs overlap. Thumbs' `loop()` hands out covers
  the same way today.
- **The order**, when the worker is free: the update step's build
  (priority 1; nothing here holds it, N12's safe point decides when it is
  asked); then nothing while a list moves, covers included (Thumbs' rule;
  on a lit screen only: in the dark none is seen moving, `listHolds()`,
  2026-10-14); a cover (priority 1, 0 while a list moves under it),
  whatever the audio;
  the save; then one job at a time, the first with work: the walk, a
  compaction, the scan, the DJNB check (priority 0). While the update step
  holds the worker (its fence to the save's end) the last four wait;
  covers don't. The scan's file comes from 3.3.3's sources in order: the
  playing track, the queue's next 3, the 200 after them, the Library
  tab's album or folder, the rest. The glue says which have a Pending file,
  once D's to-do is known (after the boot's walk).
- **The yields**, for the save and the background work, the first that
  applies (its name is the console's `gs` line): the battery floor (the
  scan and the DJNB check only); input in the last 0.5 s; playing with the
  ring below half; an underrun in the last 30 s; a decode pass over 40 ms
  in the last 5 s; a track change (from the decoder's end of file on the
  heard track to 2 s after the next is first heard: a gapless join, a
  start's or a skip's first audio); a seek, and the 2 s after; a pairing
  or a link being set up, and the 3 s after a link event (up or down); the
  headphones' radio link up with A2DP not yet over it, at most 8 s from its
  rise, and the 3 s after it ends or the 8 s run out; a link whose AVRCP
  isn't up yet, at most 10 s from the link, and the 3 s after AVRCP comes
  up or the 10 s run out (2026-11-19: "The wait for AVRCP" and "The radio
  link's set-up" below).
  3.3.4's "an underrun since the last step" counts from the pass that sees
  it, and each window from the last pass its cause was seen. Three are new:
  input (a tap's redraw shares the SPI bus with the card); the long decode
  pass (G6 is 30 ms, and the 0.7.0 soak measured passes up to 30.5 ms on
  MP3 and 32.7 ms on FLAC with no scan, so over 40 ms the decoder waited
  for the card); and the settle after a link event (A2DP's start, AVRCP's
  handover). Each is a `Config` value (ESTIMATED; L3 and L5 measure). The
  settle was never measured against AVRCP: AVRCP's coming up wasn't a link
  event, and it comes 3.73-3.80 s after the link on Powerbeats Pro
  (MEASURED, four boots), so a 3 s settle released the work before it,
  until the wait for AVRCP (`btControlWaitMs`, 10 s, set from that
  measurement and the same headphones' ~7 s once a stream had started
  before their AVRCP: ARCHITECTURE.md's late probe).
  Playing, and the battery above the floor, hold nothing.
- **The battery floor (U13)** holds the scan and the DJNB check below 10%
  off USB, and lets them go on USB or above 15%; 10-15%, or a reading not
  known, keeps the state. The playing track's file is the scan's, so it
  waits too. The walk, compactions, the save, covers and the build go on:
  they are short, a cut is safe (N4), and they are what the listener sees.
- **The build right after a walk (U11):** `buildAfterWalk(added, toScan,
  msPerFile)` is true for 200 added files or more, or a scan estimated over
  60 s; else the update step waits for the scan's end. It is asked only
  after a walk that found changes. The estimate takes the scan's own mean
  step once it has one (`stepDone()`), else 18 ms a file (3.3.4's 3-6 min
  for 20k while playing, with the sector cache).
- **Where the time went:** the time spent waiting on each reason, and each
  job's steps, mean and longest step (`stepDone()`): `gs` and L3's figures.
  Since 2026-10-09 each step's units too (`stepDone(job, ms, units)`: a
  slice's walk steps, the files a scan step took, 0 when it only looked at
  rows): `gs` prints `walk: H slices (S walk steps)` and `scan: H steps (F
  files)`, and the scan's rate for U11's estimate is its time over its
  files, not its steps.
- **Slices (2026-10-09).** A step of the walk or of the scan's rest is a
  slice: `CardJobs` runs its units (a CardWalk step, a file) one after
  another until the slice has passed on the worker's clock
  (`Config::nowUs`, esp_timer), each unit whole, the next one started only
  when the last one's time still fits. `CardTasks` gives 18 ms while the
  screen is lit and 60 ms while it is dark. The loop hands the next slice
  at its first pass after one ends: lit, 5-7 ms later; dark, 20-22 ms
  later, so a dark slice under one pass would lose most of a pass whenever
  a unit takes 9 ms or more (a file of the scan; a first walk's folder,
  15 ms at priority 0 on the device), and 60 ms is three dark passes less
  a margin. (MEASURED 2026-10-09: the dark hand-off is 9.3 ms on average,
  20-22 at worst; an unchanged card's dark walk spent 3.9 s of its 27.3 s
  in 418 of them.) Since the r3 fixes the walk's dark slices are 250 ms
  (`kDarkWalkSliceUs`: about 95 hand-offs; its units are 3-9 ms, and a
  wait still cuts a slice after its folder), the scan's stay 60 ms (a
  slice of its rest holds 32 files at most); `CardTasks::waitIdle()` (the
  console's `g` commands, the idle power-off's flush) cuts a slice under
  way first. A file a loop source names (the playing track, the queue, the
  Library tab) is a step of its own; a slice of the rest takes 32 files at
  most (their paths for the loop, `CardJobs::file()`, in the scan's PSRAM,
  about 8 KB). The record for Now Playing's overlay is the step's last
  file's: a slice that read the playing track before its last file shows
  its tags at the next build (it is the playing track's own step first
  whenever it is Pending). Why: a unit a hand-off made the loop's sleep
  the floor of every unit (N11's walk 7,774 hand-offs, about 2.7 min with
  the screen dark; its scan at least 7 min).
- **A slice under way is cut** (`Out::cut`, `CardJobs::cutSlice()`): the
  pass that sees a list move, or any yield above apply (the battery floor
  too, for the scan), drops it to priority 0 and has it end after its
  unit. So a wait holds the walk and the scan within one unit and a pass
  (a folder's listing, a file: as with one-unit steps), not a slice and a
  pass. `gr`, `gr!` and `gv` cut it too (`askRest()`, the 2026-10-09
  review: the rest of the slice went on in the new mode from the middle
  of the View, and a `gv` whose slice reached the View's end ended with
  part of it). Each file a slice took says whether `gv` verified it
  (`FileDone::verified`): a slice that verifies the last files and
  reaches the rest's end has the mode back at Normal by `finish()`, and
  `CardTasks` counted those files as the scan's ("Reading tags" up by as
  many as 32; review).
- **The priority decision (2026-10-09).** Priority 0 shares what the loop
  leaves with the idle task, about half of it (`configIDLE_SHOULD_YIELD`
  is 0: the idle task keeps its whole tick); covers measured 2-2.5x slower
  at 0 (ARCHITECTURE.md). Two ways out were weighed. Waking the loop when
  a step ends (a notification instead of its `delay()`) was not taken: it
  changes the loop's cadence for everything (the UI's frame clock, the
  power it draws) to serve the card worker; it needs `main.cpp`'s sleep
  replaced; a wake from outside (`xTaskAbortDelay()`) would also cut short
  the loop's other timed waits; and with slices the loop's sleep is no
  longer each unit's floor. Taken instead: **the walk's slices at priority
  1 while no list moves and no wait applies**, as covers: the walk is
  seconds once a boot (10-30 s at 20k, ESTIMATED), the Library tab says
  "Checking the card…" through it, input and a moving list drop it to 0
  within a pass, and its time-slicing with the loop lasts a slice at
  most. **The scan's slices at priority 1 only while the screen is dark**
  (`In::dark`: the UI isn't up and lit, `CardTasks`' `!covers`): the scan
  is minutes long, and lit the loop draws (the Dance page's 24-30 frames
  a second, list frames on 30 fps deadlines), which a step level with it
  would stretch by 1 ms turns for minutes, 3.3.4's concern; dark, the
  loop only reads touches every 20 ms. The rest stay at 0 (a compaction,
  the save, the DJNB check). The decoder (2) is above both either way.
  **Since the r3 fixes a compaction and the save run at 1 too while the
  screen is dark** (the 2026-10-09 run: a compaction about 1.75x its
  modelled card time at 0, the save 4.5-9.9 s on the worker against
  2.2 s on the loop at the boot, the slowest when idle, where the idle
  task's ticks wait for an interrupt): unsliced (a compaction is 12-16 s, the save 1-2 s),
  they drop to 0 the pass the screen lights and run on below the loop;
  the DJNB check stays at 0.
  L2, L3 and L5 measure it (6.3.1): `gs`'s slices, the times, the
  `[stats]` line's `pass_max=` and `underruns=`.
- **The figures** (ESTIMATED from the device's 15 ms a first walk's
  listing at priority 0, and 3.2.3's and 3.3.4's costs): the walk at 20k
  10-20 s on an unchanged card, 20-30 s on a first walk (it was 2.7 min
  with the screen dark, 50 s lit at best); the scan 2.6-3.0 min idle with
  the screen dark, about 6 min lit. MEASURED on 6c2a928 (2026-10-09): an
  unchanged card's walk 27.3 s dark, 28.1 s 34% lit, 8.4-9.0 ms a
  folder on the worker against `glw`'s 5.4 ms (13.9 s: 3.2.7). Where the
  rest went: KnownD read `tags.bin` (3.7-4.1 MB) through a 4 KB scratch,
  its walker's streams 768 B each, so about 7,000 single-sector card
  reads (about 5 s); the hand-offs (3.9 s); KnownD's parsing and the
  loop's share of core 1 (about 4 s, inferred). Since the r3 fixes KnownD
  has 16 KB (`CardJobs::kKnownScratch`: about 1,400 card commands for the
  same 6,900 sectors, `test_card_io`), the dark slices 250 ms: about
  19-23 s dark, 25-31 s lit (ESTIMATED; the floor is `glw`'s 13.9 s, D's
  2.7 s and the parsing: going lower needs relative paths, `FF_FS_RPATH`,
  a framework rebuild).
- **Bluetooth holds the walk too:** a page of the remembered headphones is
  a link being set up (`btSetup`), and the 3 s after it. On 2026-10-08 it
  held the boot's walk about 13 s past its 2 s (pages at 74, 84 and 94 s),
  and a later session's `gs` said 34.4 s of `Bluetooth` in all. Expected
  (paging ends; the walk is background work), but the walk's own time in
  `[card] the walk: ... in M ms` counts from its first slice, after it.
- **The wait for AVRCP (2026-11-19).** Bluedroid opens AVRCP itself 3.5 s
  after A2DP opens (`BTA_AV_RC_DISC_TIME_VAL`, compiled into the shipped
  libbt.a; `bta_av_st_rc_timer`): an SDP search first, a dip of about
  5.5 KB of internal RAM for a moment (MEASURED: `gs`'s lowest while a
  step ran, 41,392 B, against the lowest since the boot; by code a 4,096 B
  response list, a 1,000 B discovery record and an L2CAP channel,
  ESTIMATED). The 3 s settle let a walk the burst held start at the link +
  3.0 s, and AVRCP came 0.73-0.80 s into it in every recorded linked boot
  (MEASURED: 3.73-3.80 s after `A2DP up`, Powerbeats Pro), with the walk's
  worker and its 7.5 KB stack up. On main 89188f4 (2026-11-19, an MP3
  playing in silent mode before the link, the link on the burst's third
  page) internal RAM's lowest since the boot was 35,916 B (MEASURED;
  `[stats]` ram=40K min=35K once AVRCP was up, 43K/42K with the walk and
  the link before it), under G5's session floor (43,008 B, OPUS.md).
  Nothing failed at it (0 underruns, 0 failed steps). So a link now holds
  the walk, a compaction, the scan and the update step's save until AVRCP
  is up (`btLinked`, `btControlUp`: `BtSink::avrcpUp()`, AVRCP connected
  since the link last went down, and the link up), and AVRCP's coming up
  is a link event (the 3 s after it); headphones that never open AVRCP
  hold it `btControlWaitMs` (10 s) from the link, then the 3 s. A link
  that drops before AVRCP ends the wait (the drop's own 3 s, as before);
  an AVRCP the headphones opened before A2DP, up with the link, leaves the
  link's 3 s alone. An AVRCP still reported up from the last link counts
  for nothing: Bluedroid closes AVRCP with the A2DP stream
  (`bta_av_conn_chg()` deletes the stream's RC) and sets it up anew on
  each link, so an `avrcpConnected()` left up is only a disconnect
  reported late or lost. An AVRCP that comes after the 10 s, or connects
  again later on the link, is a link event too: the work waits 3 s after
  it, so past the link + 13 s. A drop and a relink between two loop passes
  (a long pass while the headphones reconnect by themselves) still show:
  BtSink counts the link's flips where they happen (`linkEvents()`, odd
  while up), and a `btSeq` that moved while the link read up at both
  passes is a new link, whose wait starts again. Covers, waveforms' reads
  and the build aren't held, as before. While the wait holds
  (`Out::btControlWait`), the worker's idle task ends at once
  (`ScanScheduler::mayRelease()`, `CardWorker::release()`, CardTasks), not
  3 s after its last step. A link that comes mid-walk cuts the slice; the
  3 s idle exit alone ends the task at about the link + 3.0-3.3 s,
  0.2-0.5 s before AVRCP's set-up (before the wait, the next slice, handed
  at the link + 3 s, kept it); the release makes that margin the whole
  wait, and ends a task a cover made in the window. Only in that window (a
  page's or a pairing's wait would make each cover end and remake the
  task), with nothing handed that pass, and never while an update step is
  asked (its build must find the task); host-tested
  (`test_when_the_worker_may_go`), the release itself on the device only.
  Not covered: a compaction, the update step's save or its build already
  under way at the link isn't cut (only a slice is) and still meets
  AVRCP's set-up; a cover asked in the window makes the task again; an
  AVRCP that connects again mid-link, or one after the 10 s, cuts a slice
  and holds 3 s but doesn't release the worker (the wait is over), and its
  own SDP search comes with its connect (`bta_av_rc_opened()`, a connect
  the headphones made), before the cut. Cost: the work starts at AVRCP +
  3 s instead of the link + 3 s, about 3.8 s later on these headphones
  (about 7 s later where their AVRCP came at about 7 s, once a stream had
  started before it: a listener's PlayGate start; the link + 13 s for
  headphones that never open AVRCP), so a hand-copied file (U11) and
  "Found N new tracks" show that much later, and the Library tab goes that
  much longer without "Checking the card..."; nothing audible. MEASURED on
  the device (2026-11-19, the branch at a9c4636 with malloc's 4,095 B
  limit, ARCHITECTURE.md Build notes; silent mode, an MP3 from the boot's
  hold; OPUS.md 2.1, "G5 since the card worker"): run rd-g5-fix2, the
  sequence main 89188f4 went to 35,916 B on (the link, AVRCP 3.5-3.8 s
  after it: here a radio link the headphones opened at 10.0 s, A2DP up at
  11.92 s, AVRCP at about 15.70 s, the link + about 3.8 s), started the
  walk at about 18.70 s (AVRCP + 3.0 s, as designed; `gs`'s `Bluetooth`
  6.0 s) and went to 45,124 B since the boot (45,768 B while a step ran),
  +2,116 B over G5's
  floor and +9,208 B over main's 35,916 B on that sequence (g5h-main1b).
  AVRCP's set-up dipped about 3 KB (`[heap] bt-link` 55K min 54K, then
  52K min 51K: its 4,096 B SDP list in PSRAM now); the low is the walk, the
  link and the MP3 together. No `[card] the worker's task ends now` line
  (the walk hadn't begun at the link). The times are the PC's, as the log
  lines arrived: AVRCP's lines came at 15.77 s, in one burst behind the
  console's `D` (sent at 15.44 s, its output at 15.77 s), so AVRCP came by
  about 15.70 s: the first of those lines carries its own device stamp,
  which says so, and the walk, started 3.0 s after the pass that saw
  AVRCP, began at about 18.70 s (its end line at 50.59 s, 31,894 ms after
  it). PROJECTED (not measured): about 50 KB for a listener on a real
  stream. The same day's other run found a gap before the link: "The radio
  link's set-up" below.
- **The radio link's set-up (2026-11-19).** The wait for AVRCP starts at
  A2DP's link, and the link is set up over the headphones' radio link
  (their ACL) first: SDP, A2DP, and AVRCP with it when they open AVRCP
  too (rd-g5-fix1), else Bluedroid's own AVRCP about 3.5-3.8 s after the
  link (rd-g5-fix2). A2DP came about 0.6 s (rd-g5-fix1) and 1.9 s
  (rd-g5-fix2) after a radio link the headphones opened, and 0.72 s after
  a page of ours was answered (g5h-main1b): MEASURED, as the log lines
  arrived. A page burst or a pairing held the work
  through that (`btSetup`), but nothing held a radio link the headphones
  opened after the burst. On run rd-g5-fix1 (the device, 2026-11-19, the
  branch at a9c4636, silent mode, an MP3 from the boot's hold) the boot's
  three pages went unanswered (a radio link the headphones opened at
  12.83 s never brought A2DP and timed out 30.3 s later, HCI 0x08), the
  burst backed off at 43.17 s, and its 3 s settle released the walk at
  about 46.18 s (its end line at 81.89 s, 35,710 ms after it), about
  0.15 s after the headphones opened another radio link (46.03 s, "the
  headphones opened a radio link by themselves: A2DP next"). A2DP came up
  at 46.64 s with AVRCP's lines before it in the same burst, so no wait
  for AVRCP followed, and the walk's worker met the whole incoming set-up:
  `[heap] bt-link` 44K min 41K (g5h-main1b's, with no worker up, 51K min
  48K), internal RAM's lowest since the boot 42,544 B (42,716 B while a
  step ran), 464 B under G5's floor (MEASURED). The 7 KB between the two
  `bt-link` mins is about the worker (its 7,680 B stack and 352 B TCB). So
  the remembered headphones' radio link up with A2DP not up over it
  (whoever opened it: they, or a page of ours they answered) holds the
  walk, a compaction, the scan and the update step's save as `btSetup`
  does (`btLinkSetup`, `btLinkSetupSeq`: `BtSink::linkSetups()`), then the
  3 s from the pass that sees it end; at most `btLinkSetupMs` (8 s) from
  its rise, then the 3 s. A page of ours over a radio link already up
  with no A2DP (A2DP opened over it, its SDP and set-up again with no new
  radio link: a burst's page over theirs, a back-off's over one that
  lingers past the 8 s, as rd-g5-fix1's pages 2 and 3 went over the
  30.3 s one, the second 23.5 s after its rise) is a set-up again, its own
  8 s from the page. The pass that sees the set-up's end sees the link's
  rise too (BtSink counts the rise first, the loop reads the set-up
  first); a pass may see the link before the end, holding both waits for
  that pass, and the end a pass later holds the 3 s. Either way the wait
  for AVRCP takes over with no pass between the two waits. Why 8 s: BtSink
  leaves their radio link to them for 4 s (`kTheirSetupMs`), then opens
  A2DP over it with a burst's page, which holds the work from then on
  (`btSetup`, and the page's own set-up; in a burst already under way its
  next page goes over their link); 8 s is that allowance twice, against
  0.6-1.9 s measured, and a radio link that never brings A2DP (the 30.3 s
  one) holds the work 8 + 3 s from its rise and from each page over it,
  not for good. A new radio link waits again from its own rise: a rise, or
  a count that moved while the set-up read up at both passes (BtSink
  counts two for a radio link opened over one never seen to close, and
  for a page over one up); one that came and went between two passes holds
  the 3 s, whatever the last pass read (a set-up read up past its cap at
  the last pass, then its end and a whole set-up before this one: the
  count moved by three); its end after the cap holds nothing. While it holds
  within the cap the worker's idle task ends at once (`Out::btLinkSetupWait`,
  `mayRelease()`): the set-up's 0.6-2 s is shorter than the 3 s idle exit,
  so a radio link that comes mid-walk cuts the slice and would still meet
  its stack; a cover asked meanwhile makes the task again and the next pass
  with nothing handed ends it, for 8 s at most (a page burst's wait, tens
  of seconds, still doesn't release it). The radio link's notes and the
  count are `RadioLinkNotes` (lib/core, host-tested in
  `test_radio_link_notes`), on BtAppT, the count moving in the call that
  changes it and published by `PlayerA2dp::noteSetup()` after each change
  and every 250 ms tick: a radio link opened or a page's failure
  (`aclOpened()`); one closed (`aclClosed()`: every close reaches BtAppT,
  and the noted radio link's clears the notes whatever the remembered
  addresses became since it opened, a scan by name's find replacing the
  peer's); a page over it (`connect_to()`); A2DP's rise and drop; Forget, a
  pairing's start and its failure, and the console's `Bn`/`Bn0` (the
  remembered address changes: the notes start afresh unless linked). A
  failed Connection Complete for the noted address while its radio link is
  up keeps the notes, whatever its code: a device has one radio link, so
  it is a page of ours that met theirs (HCI 0x0B, Connection Already
  Exists, seen; another code, not seen), not that link's end. A close that
  never reaches BtAppT (its queue full) leaves the set-up counted until
  the cap, the next radio link, the link, or a change of the remembered
  address. On rd-g5-fix1's timeline the walk now starts at the link + 3 s,
  49.64 s (`test_the_set_up_after_a_back_off`, with `RadioLinkNotes` fed
  that boot's reports). Not covered: a relink over a radio link that
  stayed up after A2DP dropped (no new radio link: the drop's 3 s only); a
  compaction, a save or a build already under way isn't cut, as for AVRCP;
  radio links that open again and again and never bring A2DP: each new one
  waits again from its own rise, so short ones (2 s every 5 s) would hold
  the walk, the scan and the save for as long as they go on. None seen;
  before the set-up's wait nothing held them outside a burst (a radio link
  of theirs closed within 4 s starts none). Bounding that across radio
  links (a set-up that came to nothing making the next ones within some
  time hold only their rise's 3 s, or holding no more after a few in a
  row) is the owner's call. MEASURED on 81402fd (rd-g5-ext1, docs/OPUS.md
  2.1): a page answered, A2DP, AVRCP 3.7 s later, the walk at AVRCP + 3 s,
  the lowest 45,124 B. rd-g5-fix1's sequence itself wasn't reached on the
  device (two tries, rd-mid-ext1 and rd-mid-ext2: the headphones out of
  their case after the back-off opened no radio link and answered no
  page): PROJECTED, the set-up meets no worker, about 50 KB there (its
  `bt-link` min 41K and the worker's 8 KB), and the session's lowest
  becomes the walk, the link and the MP3 together, about 45 KB as on
  rd-g5-fix2 and rd-g5-ext1.
- **millis()'s wrap:** a window is cleared once it has passed, so an old
  one can't come back 24.8 days later (a device on USB for weeks).
- **The glue's inputs (N10):** `listMoving` is the page's `animating()`
  (none while the page draws no frame: the screen dark, a modal over it,
  since 2026-10-14; the Library's search's work is its page's
  `animating()` too). From 2026-10-30 until the rail's three buttons
  (2026-11-30) a finger on the list's A-Z rail was a term of its own (a
  scrub, or resting on it: the walk and the covers had been found running
  under every scrub on a 19,478-track card); a finger on the buttons now
  presses the list's scroll as one on a row does, which `animating()`
  counts, but not between the pages of an arrow held (each page a jump:
  the scroll rests);
  `input` is `stepIdle()`'s, or `listMoving` (so the walk, the scan and a
  compaction wait the input's 500 ms of quiet after a fling comes to
  rest too); the ring and the underruns are the backend's
  `bufferedMsNow()` and `underrunsNow()`; `decodePassUs` needs a peak the
  decode task raises after each pass and the loop takes (swapped to 0);
  `decoderAtEnd` and `trackSeq` are the backend's join state and heard
  token; `btSetup` is `pairingUnderWay()` or a page burst (BtLink Paging),
  `btSeq` counts the link's ups and downs (since 2026-11-19 BtSink's
  `linkEvents()`, counted where they happen: odd while up, and `btLinked`
  is its low bit, one read for both), `btControlUp` `avrcpUp()` (AVRCP on
  the link that is up), `btLinkSetupSeq` BtSink's `linkSetups()` and
  `btLinkSetup` its low bit (the radio link being set up, read before the
  link's events); `battery` is -1 until read (main.cpp's snapshot clamps a
  failed read to 0 today, which would hold the scan).
- **`LibraryWrite`** (after `QueueWrite`, before `Busy`) holds for the
  whole update step, from the queue's flush (3.4.2, step 1) to the end of
  `library.idx`'s save, and for a whole compaction, not only for their
  renames (3.3.5): the step gives the queue's memory to the build
  (`QueueModel::release()`), so the idle power-off's `flushNow()` in the
  middle would write the queue empty, and both are seconds of work. The
  sleep timer turns the power off only through the idle countdown (it
  pauses, and the countdown runs from the pause), so the blocker covers it
  too. As built (N10), `stepIdle()` feeds it `CardTasks::libraryWrite()`:
  true for every compaction step and, since N12, from the update step's
  fence (the queue's flush) to its save's end on the card worker (3.9).
  (2026-10-08 review: this said main.cpp didn't feed it yet.)
- **Proven on the host:** `test_scan_scheduler` holds each yield for
  exactly its window after its cause, in its order; the battery's
  hysteresis and the jobs it holds; covers first and the build before
  everything; one step at a time and each step's priority; the jobs' and
  the sources' order; a 60-day run across millis()'s wrap; and a random
  session of 900,000 passes (about 5.6 simulated hours, across the wrap)
  against a model of the rules written apart from the code (each cause as
  the last time it was seen, in 64-bit time): every answer equal. Six
  mutations of the rules (an off-by-one window, two yields swapped, the
  floor's resume at 15%, the DJNB check unfloored, covers during a moving
  list, no baseline for the counters) each fail it. Since 2026-10-09:
  each step's priority with the screen lit and dark, a slice cut (and
  dropped to 0) by each wait and a moving list but no other step, the
  battery floor cutting the scan's and not the walk's, each step's units
  and the scan's rate a file; the model has `dark` and `cut` too.
  `test_idle_policy` adds `LibraryWrite` to every blocker's test and to
  the random run, and runs the real `SleepTimer` into `IdlePolicy`: an
  update step at the end of the countdown after the timer's pause holds
  the power-off until 20 min after it ends, an update step in the warning
  ends it, and one in the release cancels it.

### 3.4 The builder

#### 3.4.1 Inputs and the merge

- **Two streams in canonical order:** T (valid per 2.5) and D (always
  compacted before a build). The build is a 2-way streaming merge with
  two 8 KB PSRAM buffers and no hash map of paths.
- **Checked while streaming.** T's section CRCs and 2.4.3's order checks
  are computed as the merge reads; a failure is known only at the end
  (or wherever the order breaks), so it **restarts the build from D
  alone**, T absent, before anything is shown. D, the device's own file,
  gets the same checks; a bad D is dropped and rebuilt by the walk and
  the scan.
- **The listing** (which files exist) is D's entries. When D's walk
  identity is older than the root's (no walk since the commit), T's paths
  count as present too: section 2.9's "before the first walk". Then D's
  Software rows whose paths the new T no longer lists are dropped (the
  commit deleted those files or gave them up; the walk re-adds any still
  on the card), so no ghost tracks are browsable for the 10-20 s before
  the walk. A T path a walk at this commit didn't see is left out.
- **Per path,** section 2.9's rules: T if fresh, else D if its size and
  time are equal, else the path. The chosen record's `known` fields are
  used; any other field comes from the path parse (`readNames()` in `LibraryIndex.cpp`).
- **Per album and per artist,** part 5's election rules.

#### 3.4.2 The update step (the only rebuild path; also the boot's)

**Preconditions:**

- the journals compacted;
- a safe point: nothing plays, or the playing track has at least the
  pause's length left with a margin (20 s at first; since 2026-10-09 the
  last step's measured pause and 5 s, at least 20 s and at most 30 s:
  "As built" below) and there was no seek in the last 2 s (so the decoder
  can't reach its end of file and ask for the next path while the index
  is down);
- no Auto DJ pick owed (since 2026-10-13: docs/AUTODJ.md): when the
  queue's last entry plays and Auto DJ's pick is due but its index still
  joins or reopens, the step waits before its fence until the pick lands
  (`UpdateEnv::autoDjOwed`, `LibraryUpdate::Wait::AutoDj`, "Auto DJ's
  pick" in `gs`). A held Auto DJ (Repeat One, the sleep timer's End of
  queue, its failure pause) never owes one;
- a memory check: free PSRAM plus what the step frees is at least 1.1 ×
  the estimated build peak, and the largest free block
  (`heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM)`) at least the
  arena's estimate. Otherwise a toast says "Library updates at next
  boot", the step writes the **build-at-boot marker**
  `/.player/build.req` (an empty file), and the next boot builds before
  the UI, on a fresh heap (3.2.2's first row). Without the marker that
  boot would load the old index, whose hard inputs still match, and meet
  the same memory check again, every time. Auto DJ's join counts in what
  the step frees, but those of its blocks that fit no smaller free block
  sit at the top of the largest free block (since 2026-10-14;
  docs/AUTODJ.md 6.2), which the check's look at that block can't see
  past: when the check fails only because the new track table fits no
  block (not for room, and not after `gb!`), the join is given back,
  PSRAM measured again and the check made once more
  (`LibraryUpdate::setGiveBack()`; the join comes back after the step's
  Live, or at once when it defers). So Auto DJ never defers a step. The
  Library's search's block (about 188 KB at 20,000 tracks, held while a
  search page is in the Library tab, whichever tab shows) counts in what
  the step frees too (the fence closes it), and the same give-back gives
  it back first, its pages with it: carved from the largest free block's
  low end, it splits that block (docs/ARCHITECTURE.md, the Library's
  search).

**Who runs what.** `LibraryIndex` is loop-task only, and a build of
several seconds on the loop would freeze touch, the redraw,
`bt_.update()`, the queue saver and `IdlePolicy`. So:

- steps 1-3 and 5 run on the loop;
- step 4, the build, is a job on the card worker, at priority 1
  (3.3.4). The worker runs one job at a time, so the scan, the
  compaction and the walk are paused until the save (step 6) is done:
  nothing writes or removes `tags.bin` or the journals while the build
  streams them (`FF_FS_LOCK` is 0 in this build, so FatFs wouldn't
  refuse an `f_unlink` of an open file);
- the "Updating library" state of step 2 is the fence: while it holds,
  nothing on the loop reads `LibraryIndex` or `TrackCatalog`;
- a portable `LibraryUpdate` state machine (N12) owns the sequence, the
  safe point, the memory check and the marker, host-tested like
  `test_idle_policy` (as built: 3.9).

**The sequence:**

1. `queueStore.flushNow()`: `queue.txt` now *is* the queue.
2. The UI enters "Updating library": Now Playing keeps a copy of the
   playing track's title, artist and album; the lists show the status
   line; queue edits and seeks wait; the decoder keeps its open file.
3. Free Thumbs' pools (about 315 KB; `libraryChanged()` clears them
   anyway), AutoDJ's maps, the queue's entries and undo snapshot (a new
   `QueueModel::release()`), and **the old index** (`LibraryIndex::clear()`).
4. Build, on the card worker: `begin(Sizing)` from the headers' counts
   (exact: no doubling, no slack), the merge feeding `addRecord()` and
   `addFile()`, then `finish()` (sort, votes, views, trim). A bad CRC or
   order in T restarts it from D alone (3.4.1).
5. Live again, on the loop: re-read `queue.txt` with `restore()`'s logic,
   carrying the resume start point as `remap()` does today, its sinks
   pre-sized from the file's entry count; lengths from the index;
   AutoDJ's join (3.5), reading DJRF, DJPH and STRS and checking their
   CRCs as it reads (0.36 MB at 20k; AUTODJ-INDEX.md 11.2); Thumbs' pools
   back; `userInterface->libraryChanged()`.
6. Save `library.idx` on the card worker, aside then renamed, under the
   `LibraryWrite` blocker; then remove the marker if there was one. The
   index isn't changed while it is written. AutoDJ may use the MPDJ as
   soon as step 5's join ends: it checks each slot as it reads it
   (AUTODJ-INDEX.md 8.5).

**Auto DJ as built** (2026-10-13/14, docs/AUTODJ.md; ARCHITECTURE.md's
loop pass): step 3 is `AutoDj::fence()`, before the old index goes (the
maps' bytes in the step's `alsoFreed`; its DJ marks' positions noted
first). Step 5's join isn't part of the pause: `AutoDj::live()` after the
read-back carries the marks and the session, and the join runs again
afterwards in slices on the loop, on the new track ids, only while Auto
DJ is on (switched off, nothing is joined and the step frees nothing of
it). Behind the fence Auto DJ picks nothing.

(2026-10-13: MPDJ v1's whole-file check, a 6 MB pass over DJNB once per
commit at priority 0, is gone with v1. ScanScheduler's DJ check job, built
for it and mentioned in 3.3.4, 3.3.9, 3.8 and 3.9 as built, was removed
the same day by the AutoDJ engine's first commit (AUTODJ-INDEX.md 11.8);
those sections tell it as it was built.)

**Time (ESTIMATED from MEASURED rates):** docs/UI-SPIKE.md measured the
index build on the device at 10,000 synthetic tracks: adding them
1.1-1.3 s idle and 2.0 s while an MP3 plays, finishing (sorts, views,
trim) 0.6 s idle and 1.0 s during MP3. Scaling the adds linearly and the
finish as n log n, at 20k:

| Part of the pause (steps 2-5) | Idle | While an MP3 plays |
|---|---|---|
| Reads: T's and D's sections, about 6 MB at 1.2-1.7 MB/s | 3.5-5 s | 3.5-5 s |
| Adds | 2.2-2.6 s | about 4 s |
| Finish | about 1.3 s | about 2.1 s |
| The queue's re-read, 20k lines (3.2.5; at most 5,000 since the cap: 0.4-0.5 s) | 1.5-2 s | 1.5-2 s |
| AutoDJ's join | 0.3-0.5 s | 0.3-0.5 s |
| **The pause** | **about 9-12 s** | **about 11-14 s** |

(As built, the join is after the pause, not in it: above. MEASURED on
2026-10-13 at 19,410 tracks, on the build before the fix round: 2.1 s
idle, 7.2 s after a fence with an MP3 playing; the fix round's shorter
slices and 2 ms loop wait are not measured yet: docs/AUTODJ.md.)

The card reads busy-wait the CPU (3.3.4), so they don't overlap the
adds. A short queue takes 1.5-2 s off; a full one since the queue's cap
(5,000 lines, 3.5) about 1-1.5 s, which the table keeps as margin until
L4 measures. At 2k the pause is about 1-1.5 s.
The save follows in the background (about 1.8 MB at 0.5-1 MB/s, 2-4 s).
The safe point's 20 s still covers the worst case, with about 6 s to
spare (the decoder asks for the next path only near its end of file); if
L4 measures a pause over about 16 s, the safe point grows with it.

**MEASURED on N11's card (6c2a928, 2026-10-09), and the r3 fixes.** The
update step's build took 16.2 s with the screen dark and nothing playing,
18.3 s with the screen dark and the hour of silence's tone playing, and
18.8 s with the screen lit by the runner's probes (a stub played about
4 s of it); no build ran while an MP3 decoded. The same D built at the
boot, alone on the loop, 13.6 s. Against the table: `finish()` is
about 3.8 s at 19,410 tracks, not 1.3 (its views' sorts reach into the
track table and the strings in PSRAM, and on the records' order
`std::sort` made about 1.54 million compares on the two big views: 3.9);
reading D's 3.6 MB was about 3,300 card commands, nearly all of one
sector (about 4-5 s); and the build shares core 1 with the loop and the
audio (+2.6 s dark and idle, +4.7 s with the tone, +5.2 s lit). The save
took 4.5-9.9 s on the card worker
at priority 0 (the slowest idle) against 2.2 s at the boot on the loop:
`library.idx`'s pieces started mid-sector, half its 863 card writes a
single sector. Since the r3 fixes: the views' sorts are `idsort`'s (about
0.49 million compares, ESTIMATED 1-2 s off), D's streams read whole
sectors (2,041 card commands, `test_card_io`), the save's pieces end on
the file's 4 KB boundaries (424 card writes, 25 of one sector) and runs
at priority 1 while the screen is dark. ESTIMATED: the build about
13-15.5 s dark with nothing playing, 15.5-18 s lit or with audio playing
(about 1.4-2.4 s off each; the tone's build measured, an MP3 decode's
not, and likely slower than the tone's); the save about 1-2 s dark,
2-4 s lit. 7-9 s is out of reach on this card (D alone is about 3.6 s of
card time, and the build shares core 1 by design). The lit and the
playing builds were over 16 s on 6c2a928 and may still be: the safe
point isn't grown yet, since a track that ends inside the fence is safe
either way
(gapless on, it joins; off, the next waits, paused: 3.9) and the next
run's L4.1 measures the fixed build first.

**MEASURED on N11's card (062bd1f, 2026-10-09, run 4), and the safe point
as built.** The step's build took 15.4 s (the fence up 15.5 s) dark with
nothing playing, 17.5 s (17.8 s) with the hour of silence's tone and the
screen dark, 18.4 s (18.6 s) lit with the runner's probes and a stub
playing; the same D built at the boot, alone on the loop, 11.3 s. So the
r3 fixes took about 0.4-0.8 s off, not the 1.4-2.4 s estimated: dark and
idle at the top of its 13-15.5 s, and with audio or the screen lit about
17.5-18.5 s at 20k, over the 15.5-18 s (an MP3 decode is still
unmeasured). Over 16 s, so the safe point grows with the pause
(`LibraryUpdate::safeLeftMs()`, `test_the_safe_point_follows_the_pause`):
the heard track must have the longer of the last step's measured pause
(its fence, Fence to Live on the loop's clock, of a build that ran
whole) and the estimate from the index's tracks (1 ms a track, from the
fence with audio: about 19.4 s at 19,410) left, and 5 s more, at least
20 s, at most 30 s: 24.4 s on N11's card (its estimate, 19.4 s, is over
the lit 18.6 s fence), more after a longer fence (an MP3's, say), 20 s
below about 15,000 tracks. The 30 s cap keeps tracks of half a
minute and more able to make one; a pause past 25 s isn't covered whole,
and the fence's own rule (a track that ends inside it joins the next, or
the next waits, paused) is the backstop as before. `g` prints the safe
point (`[index] the update step's safe point: …`), and `gs`'s scan line
the length it waits for (`waiting for the safe point (24.4 s left of the
heard track)`): whole since run 4's review (`TagConsole::scanLine()`'s
96 B line cut the update step's clause off, so on 062bd1f and before `gs`
never said the step was asked; 224 B now, for 208 B at most).

**Callers:** the end of a scan; a walk that found changes; `g0` and `gb`;
the UI's "Try again"; the boot (3.2.2). Today's `rebuildLibrary()` in
`main.cpp` becomes this step, and `QueueStore::remap()` goes through
`queue.txt` instead of its in-PSRAM text copy (a doubling `MemorySink`),
which fails at about 15k entries (metascan section 6.2).

#### 3.4.3 `library.idx` v7

| Record | Size | Fields |
|---|---|---|
| **Track** | 32 B (was 24) | `name`, `title` (a slice of the name when the tag title is a substring of it, about 88% of files; else an interned string), `folder`, `album`, `artist` (the folder artist, unchanged for Go to and `notePlaying`), `trackArtist` (the display join, kNone when it equals the album's line), `titleLen u8`, `format u8`, `disc u8`, `flags u8` (the record's source, a JPEG picture, compilation, pending), `number u16`, `durationS u16` |
| **Album** | 28 B (was 20) | `name` (the display name), `artist`, `folder`, `firstTrack`, `trackCount`, `artistLine` (a string), `year u16`, `discs u8`, `flags u8` (`kLoose`, a transfer thumbnail) |
| **Artist** | 20 B, unchanged | `name` is the display name |
| **Folder** | 36 B, unchanged | |

- **The header:** magic MPLI, `kVersion` 7 (6 from N2's records to
  0.12.0; 5 before them), the record sizes, `rulesVersion`, the inputs
  (hard: the transfer's identity and whether T was present; soft: D's
  headerCrc and journal sequence), a `buildStamp`, the counts, the A-Z
  buckets, the FNV trailer as before. `kCountWords` is 24: h[17]
  the string bytes, h[18]-h[21] the four counts, h[22] the mood words (0,
  or the track count) and h[23] the tracks whose word isn't 0, then the
  buckets. The blocks follow in memory's order, the strings, the four
  record tables, the views and last the mood words, then the sum. v7's
  records are v6's.
- **The loose-tracks album** keeps the name "" and gets `kLoose`:
  `SleepTimer`'s end-of-album rule and the "(loose tracks)" rows test
  that "" today, and switch to the flag. Every place that names an album
  goes through `librarytext::albumShown()` (and an artist through
  `artistShown()`): the rows, headers and sheets, Now Playing, and since
  2026-10-09 (B1) the console's `ql` and its `[queue] playing …` lines,
  which printed the index's "" (`DJ Yagal -  (3)` on N11's card: the 12
  artist folders with loose tracks, blank before the tags too), and since
  run 4's review `g`'s `[index] artists A-Z:` line ("(no artist folder)"
  for the files right under `/music`, first in the list). Its sort
  key is "" as well: the loose albums open the Albums A-Z under '#', as
  "(loose tracks)" would.
- **`rulesVersion` 2** (2026-10-09): a blank title or album value
  (White_Space alone) names nothing (5.4), so no album is ever named by a
  blank value. The first boot after that firmware finds library.idx
  Outdated and builds from the records once.
- **`rulesVersion` 3** (2026-10-10, [I18N.md](I18N.md) phase 0):
  textfold's order and `sameName()` changed, in one step (5.4's "Views"
  and "As built"): names composed to sort, U+0080-009F as cp1252,
  fullwidth ASCII and Latin Extended-B and Additional folded, other
  scripts by script and letter, an artist folder in another script
  matched to its tags. Again the first boot after that firmware finds
  library.idx Outdated and rebuilds it once: from the records on a card
  that has them (no walk, no scan, the records as they are); by a walk on
  a card with none (a card-reader card before its scan has written D), as
  `load()`'s Outdated says.
- **`rulesVersion` 4** (2026-10-10, [I18N.md](I18N.md) phase 2): the kana
  sort as one script (katakana as hiragana, a small kana as its large
  one, a voiced kana just after its unvoiced one: ヴ after ウ), halfwidth
  katakana as the fullwidth, and a Hangul consonant alone
  just before the syllables it begins; `sameName()` the same way. The
  first boot after that firmware rebuilds library.idx once, as for 3.
- **`rulesVersion` 5** (2026-10-11, [I18N.md](I18N.md) phase 3): a
  compilation's elected line, "Various Artists" (stored in English as
  before), marks its album `kVarious`, so the line is drawn in the UI's
  language; the votes and the orders are 4's. The first boot after that
  firmware rebuilds library.idx once, as for 3 (from the records: about
  10 s at 20,000 tracks).
- **`load()`:** Loaded (compare the inputs: a hard mismatch, or the
  build-at-boot marker (3.4.2), rebuilds from the records at boot; a soft
  one keeps the index and rebuilds at the
  scan's end); Outdated (versions 1-6, or an older `rulesVersion`: build
  from the records, else walk; a v6 file, which has no mood words, costs
  one rebuild); Corrupt (a short, damaged or foreign file, a newer
  version among them: 0.12.0 and the
  other v6 firmware see v7 this way and build their own v6 from the
  records, else by a walk; a v5 firmware sees v6 and v7 so too and
  rebuilds its own v5 from a walk, ignoring `/.mstream` and D; this
  firmware reads either as Outdated: one rebuild each way, nothing lost;
  the mood words' rules below); NoMemory as before.
- **The views** keep each artist's and each album's sort key (the string
  the A-Z lists sort it by: its elected sort tag, else its name), so a
  loaded index can give the rail, a row's letter and the jump grid the key
  the order and the buckets use (`artistSortKey()`, `albumSortKey()`).
- **The mood word** (v7; MOOD-FILTERS.md 5.4, built in its stage S2): a
  u16 per track id (`moodWord()`), made of the mood tail (2.6.4) of T's
  record when that record is the one chosen (2.9) and its tail valid,
  else 0. The builder takes it from the chosen record only: a track named
  by D's record or by its path has none, and so has every track of a
  build that restarted from D after T failed its checks (D's records
  never give one, whatever their stride; `LibraryBuilder::Result`'s
  `withMoods` counts the tracks given one).

  | Bits | Field |
  |---|---|
  | 15 | analysed: the record has a valid tail |
  | 14 | voice NULL |
  | 13-11 | valence |
  | 10-8 | energy |
  | 7-6 | instrumental |
  | 5-4 | acoustic |
  | 3-2 | party |
  | 1-0 | danceable |

  A value's bucket is 0 under 30, 1 for 30-49, 2 for 50-69, 3 for 70 and
  up. A scale's field is `side << 2 | bucket`, the side being its order
  bit (1: sad, aggressive); bucket 0 stores 0, and 4 means NULL. The other
  four store their bucket: a NULL tag stores 0, which never holds, and a
  NULL instrumental sets bit 14 (`moodfilter::wordOfTail()`). Word 0 is
  no row, or no valid tail. The block starts at the first track with a
  word, sized as the track table, the tracks before it 0, and `finish()`
  trims it with the others; with no word on any track there is no block
  (0 bytes, h[22] 0), and `clear()` always drops it. The words go last,
  before the sum (the header above). `computeStamp` is unchanged: a word
  doesn't change what a track id means. 2 B a track: 38,826 B at 19,413
  tracks (MEASURED 2026-11-06), 40,000 B at 20k (MEASURED-HOST; 3.5).
  `load()` finds the file Corrupt when h[22] is neither 0 nor the track
  count, when h[23] is over h[22], or when h[22] isn't 0 and h[23] is (a
  writer of no word on any track writes no block); a short block is
  Corrupt and one it can't allocate NoMemory, as for the other blocks. A
  v6 file is Outdated to this firmware (one rebuild); v7 is Corrupt to
  older firmware, which rebuilds its own, so a unit that alternates
  firmware rebuilds at every boot (no data risk).
- **The filter** (`q`, 11 bits; MOOD-FILTERS.md 5.4) reads the words:
  bits 0-1 valence (0 none, 1 Happy, 2 Neutral, 3 Sad), 2-3 energy (0
  none, 1 Relaxed, 2 Neutral, 3 Aggressive), 4-5 voice (0 none, 1
  Instrumental, 2 Vocals), 6-8 tags (1 Acoustic, 2 Party, 4 Danceable,
  every one set must hold), 9-10 level (0 Standard, 1 Strict, 2 Loose).
  Any of bits 11-15, voice 3 or level 3 makes the whole filter invalid,
  and it reads as 0: no filter, Standard. A level alone filters nothing.
  A level reads the buckets as need / under: Strict 3/1, Standard 2/2,
  Loose 1/3. Happy (Relaxed) holds when its field's side is 0 and its
  bucket at least need; Sad (Aggressive) when the side is 1 and the
  bucket at least need; Neutral when the bucket is under `under`;
  Instrumental and a tag when the bucket is at least need; Vocals when
  bit 14 is clear and instrumental's bucket is under `under`. A NULL
  field fails its own scale only, and the groups are ANDed, so word 0
  passes no filter that sets a group. That is mStream's predicate
  (`src/api/mood-filter.js`) at its three bars, on / mirror .7/.3, .5/.5
  and .3/.7, exactly: `moods.json` (2.17, item 9) checks every predicate
  on every row against its SQL. Under a filter that sets a group, an
  album (a folder) matches when `2 × pass > analysed` over its tracks on
  this card, so one with no analysed track never does; under one that
  sets none, every album matches, as every track does
  (`moodfilter::Tally::unfiltered`).
- **Size at 20k (ESTIMATED):** tracks 640 KB, albums (about 1.8k) 50 KB,
  artists 14 KB, folders (about 2.6k) 94 KB, views about 200 KB (the sort
  keys about 10 KB of it), strings
  about 0.8 MB (today's names about 0.68 MB plus about 0.12 MB of tag
  strings): **about 1.75-1.85 MB, 88-92 B per track** (75-79 B today,
  MEASURED). The mood words add 2 B a track. MEASURED-HOST (2026-11-06,
  20k synthetic tracks built from T's records): 1,821,680 B, 91.1 B a
  track, with tails (MODELLED 90.6), against 1,781,680 B, 89.1 B,
  without; the build peak 2,031,879 B against 1,991,879 B: the words add
  exactly 40,000 B to each. MEASURED on the device (2026-11-06, 19,413
  tracks, 17,954 with a word): 1,748,476 B, 90.1 B a track, against
  1,709,650 B, 88.1 B, from the same card's T records without tails: the
  38,826 B block (3.5).

#### 3.4.4 As built (N2)

What the code decided where the design left room, and what it measured on
the host:

- **The votes count as the records arrive**, over each album's and each
  artist's run of tracks (the builder adds files in canonical order, so a
  folder's tree is one run), in a fixed scratch from the index's hooks
  (about 42 KB: 1,024 strings, 64 years, 512 artist candidates), not in
  `buildViews()`: keeping every track's tag strings until `finish()` would
  cost 0.4-1 MB at 20k. A record added out of that order still indexes; its
  album takes the names its last run elected.
- **The strings live in 64 KB chunks** (a loaded index: one block the
  chunks point into), so their size needs no estimate, no doubling and no
  copy. The record tables are sized from the headers' counts (upper
  bounds) and trimmed by `finish()`, in place when the allocator gives a
  shrink hook (`heap_caps_realloc` on the firmware: N10's glue), else by a
  copy as before.
- **Stage A's order inside an album applies to an album with a record**
  (the album flag `kTagged`); an album of path names alone keeps today's
  order (folder, disc, number with none first, name). So a card with no
  records indexes exactly as today, to the byte apart from the version
  and the record sizes: `test_library_index`'s path tests pass unchanged.
  Track flags also say which of the title, the number and the disc are the
  record's (`kTagTitle`, `kTagNumber`, `kTagDisc`).
- **`load()` keeps `Stale`** for a hard-input mismatch, and the walk
  signature is one of the hard inputs (N10's boot stopped computing it on
  the card: a saved one doesn't match, 3.8).
- **Sort tags:** an album's `albumSort` comes with its winning album
  value, an artist's with its winning display (`albumArtistSort` for an
  album-artist display, else `artistSort`); the A-Z rails follow the sort
  keys, which the views keep (3.4.3), so `LibraryPage`'s rail, its rows'
  letters and the jump grid key on them too. A sort tag is trimmed of
  White_Space, and one with nothing left (a lone tab, which 2.3.6 stores
  as a space) is no sort tag, as 5.4's orderName says. A name's leading
  White_Space doesn't count in its key either (run 4's review): an album
  value keeps its bytes, so one tagged " Zebra Songs" is shown so but
  sorts under Z, its rail letter and bucket Z, not first among the '#'
  rows; the key is the name's bytes past it, an offset inside its string
  (no string interned). Trailing White_Space only orders a name after
  the same name without it.
- **The builder's inputs from N4 and N5** are interfaces: D's statuses
  (DSTA) through `LibraryBuilder::DeviceRows`, the folders' cover facts
  (DFLD) through `FolderFactsSource`; with no statuses every D record is a
  full one. T's THUMB folders are collected from its folder steps (8 bytes
  each).
- **Sizing when T lists** (no walk since its commit: the boot after a
  transfer): D's Software rows are T's files (counted in T's header) or are
  dropped, so the index is sized from T's counts plus D's rows that aren't
  Software and the folders on their paths, which DSTA's header carries
  (`DeviceRows::ownCounts()`, N4). Without them every D row counts too,
  and at 20k right after a transfer (a Software row for each file) every
  block would be twice as big: a peak of 2.90 MB instead of 1.99 MB, and a
  1.28 MB track table where 3.5 counts 640 KB.
- **nameKey's tables are Rust's own** (`tools/unicode_case.rs`, Unicode
  17.0 from rustc 1.98), checked against std code point by code point
  (`test_name_key`).
- **U8 (decided: the default stands) and U9 (b)** keep the proposed
  defaults behind `LibraryBuilder::kTransferBeatsRescan` and
  `LibraryIndex::kHandCoverBeatsThumbnail`.
- **Measured (host):** the tagged synthetic library (`LibrarySynth`) in
  the user's shape, with the measured disagreement rates and name lengths,
  at 20k: **1.78 MB, 89.1 B a track** (strings 0.78 MB, views 0.20 MB with
  the sort keys); **a build peak of 1.99 MB**, the builder's own 58 KB
  included, walked or with T listing after a transfer. Built from T and
  from D, the same files give the same bytes once the tracks' sources are
  cleared, when the two records' lengths are equal; with the device's
  50 ms shorter (2.17 item 3's encoder delay), 133 of 3,000 tracks are a
  second shorter, and the rest is the same bytes.

### 3.5 Budgets

**PSRAM at 20k tracks, with AutoDJ loaded** (ESTIMATED from MEASURED
counts):

| Item | MB | Basis |
|---|---|---|
| Free with the UI up, today (77-track card) | **2.77-2.90** | MEASURED (dev.log `psram=`) |
| `library.idx` v7 | −1.75 to −1.85; −0.04 more with mood words | 3.4.3. The mood words: 2 B a track, one block, only when a track has one: 40,000 B at 20k (MEASURED-HOST), 38,826 B at 19,413 tracks (MEASURED 2026-11-06) |
| The queue, full (the cap: 5,000 entries), with its undo snapshot | −0.12 | 12 B per entry, twice (`QueueModel`). With no saved queue the boot queues the library's first 5,000 (`queueEverything`), so a full queue is the *default* on a big new card; `assign()` takes no snapshot (0.06 MB), and the first edit after it adds one. A whole-library queue of 20k was −0.48 (−0.96 untrimmed) before the cap |
| AutoDJ: u16 maps, filters, 7 cached slots | −0.16 to −0.17 | MPDJ v2's engine, AUTODJ-INDEX.md 11.6 (the v1 draft's estimate was −0.17 to −0.33). As built (docs/AUTODJ.md): the join's maps and filters 160 KB at 20k, only while Auto DJ is on (155,284 B MEASURED at 19,410 tracks, 2026-10-13); the engine's one block, 19,016 B (its 7 slots in it), the glue's few KB and its `FIL`'s 4.1 KB from the boot, on or off |
| The sector cache | −0.13 | 3.2.4: 256 sectors, 135,168 B (3.2.7: 0.06 MB more than the 128 first planned) |
| The queue's tracks by their paths | 0 unless the library leaves queued files out | 3.2.2: their paths in 8 KB blocks, about as much as those tracks' names would cost in the index that lacks them |
| `DurationBook` | −0.04, or 0 once lengths come from the index | `lib/core/QueueView.h` |
| The card worker's job, only while one runs (one at a time) | −0.08 to −0.12 | the largest job: the compaction since 2026-10-09 (115 KB: its 4 KB section buffers, 1 KB run buffers, D's 8 KB; 66 KB before, 3.3.7), then the walk (about 110 KB: the 64 KB scratch, KnownD's 16 KB, DFLD's 8 KB buffer, the 2 KB Δ histogram, the journal's write buffer). The scan: its 4 KB buffer, the record, the `FIL`, a 100-record chunk, the resume set (about 60 KB), and its View (about 74 KB at 32 chunks, 53 KB before). The doubtful files go to `walk.jnl`, not RAM (3.2.3) |
| **Headroom** | **about 0.34 to 0.66** | positive in the worst case since the queue's cap (it was about −0.16 to 0.29 with a whole-library queue); the sector cache's 256 sectors took 0.06 MB of it (3.2.7); 0.20 to 0.65 with the v1 draft's AutoDJ estimate; 0.04 less on a card with mood words |

**What that forces:**

- **Covers stream.** Thumbs reads a whole JPEG into PSRAM (capped at
  2 MB), which doesn't fit at 20k. TJpgDec's input is fed from the file
  in 4-16 KB chunks instead, which also lifts the 2 MB cap. The scaler's
  about 170 KB during a decode fits only in the better half of the range,
  so transfer thumbnails (one 3.2 KB or 18 KB read, no decode) matter at
  20k.
- **The queue is capped at 5,000 entries** (the user's answer to U12,
  2026-10-07; docs/QUEUE-MODES.md section 15): Shuffle all and Play all
  on a bigger library take a random 5,000 (shuffle on) or the first 5,000
  (off); an add takes as many as fit and is refused with "The queue
  holds 5,000 tracks" when none do; the undo is always kept. Since
  2026-10-08 an add to a full queue first pushes out what already played
  (QUEUE-MODES.md 15.8), and is refused only when no played track can
  go; no new memory (the undo snapshot it needs was already in the
  budget; the played mark is a bit of each key). A longer
  `queue.txt` from before the cap loads its first 5,000 lines, or the
  5,000 from its current line on, and is written again. Its blocks are
  trimmed to their exact size after `assign()` and never grow past the
  cap.
- **During the update step:** it frees the index, the queue, AutoDJ's
  maps and Thumbs' pools (about 2.7-3.4 MB with the headroom); the build
  peak, pre-sized, is about 2.0 MB; margin about 0.7 MB or more.
  MEASURED on N11's card (2026-10-09): 2.30 MB free at the fence, the
  build's peak 1.89 MB of which the kept track block 0.62 MB, the step's
  own lowest about 0.93-0.97 MB (a replay of the build through the IDF's
  heap: 938 KB; the device's samples mid-build down to 925 KB). The
  step's line said "lowest 0 B": that was `heap_caps_get_minimum_free_size()`,
  the lowest since the boot, and the IDF reports 0 only when the heap was
  full to its last block, which happened in every session at a moment
  outside the step (the boot, the UI's start, the walk or a compaction),
  with no failure logged by the code that asked. Since the r3 fixes the
  line gives the fence's own lowest (heap_caps' local minimum, from
  the fence's frees, right after `CardTasks::fenceUp()`, to `leaveFence()`:
  the IDF's window starts at the free of its moment, so begun before the
  frees, as in the r3 fixes, it gave the level before them, often under
  the build's own low; the r3 review) and the since-boot one beside it; the
  `[stats]` line's `pmin=` and the `[heap]` stage lines' `min=` give the
  since-boot lowest every 5 s; and a hook logs every failed allocation of
  PSRAM or of 4 KB or more (`[heap] FAILED: N B (caps 0x..) in <function>,
  task <name>; PSRAM free F B, largest block L B`), which names the
  request that met a full PSRAM. The compaction's and the scan's bigger
  buffers (above) are given back before the build (the View closes at the
  fence, the compaction frees its block), so the build's margin is as
  measured.
  **That since-boot 0 B came before the player (062bd1f, 2026-10-09, run
  4, B3):** the very first `[heap] boot` line, early in `setup()`, read
  `psram ... min=0K`, and no `[heap] FAILED` line followed in any session:
  the IDF's and the Arduino core's init emptied PSRAM for a moment, and
  heap_caps' since-boot minimum never moves again. So `diag::restartLows()`
  opens heap_caps' local window at `setup()`'s first line (the `[heap]`
  stage lines' `min=` give `setup()`'s own lowest, the boot's library
  build among it) and again at its end, with one line,
  `[heap] PSRAM's lowest free: N B over setup(), 0 B before it (the
  IDF's and the Arduino core's init); pmin= and min= count from here`;
  from there `pmin=` and `min=` are the running player's lowest. The IDF
  has one local window at a time and resets the minimum only through it,
  so `diag` keeps the window running and its own floor across the windows
  it closes: the fence's window (above) reopens it, and the update step's
  line says `lowest Z B during the fence (W B since the player started)`.
  Internal RAM's lowests stay since the boot (its floor starts at the
  since-boot one). A dip in the microseconds between closing one window
  and opening the next isn't seen.
  Afterwards, in order: AutoDJ's join (a sorted array of (path hash,
  track id), 240 KB transient, then 2 × 40 KB of u16 maps; rows whose
  file is gone are skipped; above about 21-22k tracks the transient passes
  the 256 KB a single block may take, so the engine builds it in pieces,
  AUTODJ-INDEX.md 11.2), the queue's re-read (at most 20 KB
  transient, 40 KB shuffled, then 60 KB), Thumbs' pools (315 KB).
  **As built** (docs/AUTODJ.md): the queue's re-read and Thumbs' pools
  at Live, and Auto DJ's join after it, in slices on the loop, only while
  Auto DJ is on. Its transient is runs of 4,096 (top 32 bits of the path
  hash and a u16 track id: 6 B a track, 24 KB a block, 120 KB at 20k)
  and a 4 KB read buffer; it keeps the two u16 maps and a u32 filter
  word a row (40 + 40 + 80 KB at 20k): 284 KB at its peak at 20k
  (ESTIMATED), 275,952 B MEASURED at 19,410 tracks (2026-10-13). Its
  blocks are the runs (24 KB each), the 4 KB buffer and its folders'
  states (10 B a folder, since 2026-10-14) while it runs, and the kept
  ones: the two u16 maps (40 + 40 KB at 20k) and the filters, the
  largest (rows × 4: 108 KB at 27k). Each goes to a smaller free block
  that holds it, the rest to the top of PSRAM's largest free block
  (spacers hold the bottom while they are taken, never leaving less than
  64 KB free), so what is carved later comes from below them, and giving
  them back (switched off, or the memory check's give-back, 3.4.2) leaves
  that block as if Auto DJ had never joined (docs/AUTODJ.md 6.2, 7.4).
- **Fragmentation:** the arena (about 0.8 MB) and the track table (640 KB)
  are single blocks; the memory check (3.4.2) defers a build to the next
  boot rather than fail, and the build-at-boot marker makes sure that
  boot builds. (As built, 3.8: a build takes its strings in 64 KB chunks,
  and the index keeps its track table's block across the update step's
  rebuild, taken again when the new table fits, so only a load asks for
  the arena whole: a boot's, on a fresh heap, and a failed step's, in the
  hole the boot's arena left: 3.9.)
- **The mood words** (3.4.3) are one block more, 2 B a track, and none on
  a card without them. MEASURED 2026-11-06 on a Core2 v1.3 and the
  synthetic card (19,413 tracks, Auto DJ's index at 19,410 rows;
  MOOD-FILTERS.md 9.6's runs A-E):
  - **Before any tail** (T with no records, the v6 `library.idx` found
    Outdated): one rebuild from D at the first boot, 11,193 ms, peak
    1,888,702 B; the next boot loaded it in 1,504 ms. PSRAM's largest
    free block 819,188 B with Auto DJ off and 655,348 B joined, as before.
  - **T's records, no tails** (72-byte rows): built from T at the boot in
    15,777 ms, the index 1,709,650 B. A `gb` straight after that commit
    deferred to the next boot ("the track table 1213 KB fits neither the
    old one's block (606 KB) nor the largest free one (799 KB)"): until
    the walk at a commit merges, the update reserves for T's records and
    D's together (`LibraryUpdate::trackSlots()`, not changed by the mood
    words). After `gw` the update built in 20.5 s, peak 1,888,702 B, and
    the largest block joined after the walk was 335,860 B, as
    docs/AUTODJ.md measured.
  - **With tails** (17,954 of 19,413 tracks with a server row, 92.5 %; T
    5,177,713 B, 80-byte rows, minor 1): built from T at the boot in
    14,438 ms, peak 1,927,528 B; the index 1,748,476 B, its block
    38,826 B. `gm` and `--check` agree on the coverage, and `gm<hex>` and
    `--check --mood-filter` on every track and album (3.7; `gm127`: 405
    tracks, 25 of 1,707 albums). Over four filters the tracks' pass took
    5,046-11,981 µs and the albums' 14,069-30,990 µs, idle (MODELLED 2-5
    ms and 8-35 ms).
  - **Against a control firmware** whose builder sets no word (16 B
    smaller), on the card with tails, one script on each (MOOD-FILTERS.md
    9.6, runs D and E): the block costs exactly one 32 KB class of the
    largest free block at every step, −32,768 B: 786,420 B against
    819,188 B at a load boot with Auto DJ off, 622,580 against 655,348
    joined, 294,900 against 327,668 for an update with nothing playing,
    after `Dc` and for an update during the 320 kbps MP3, 262,132
    against 294,900 for one during the FLAC; inside the modelled
    −106,496 / −40,960 / +49,152 B, and every joined figure of the script
    over S1's 245,764 B (MOOD-FILTERS.md 9.5). No update logged an underrun or a
    `[heap] FAILED`; the builds took 22.1 s against 20.6 s with nothing
    playing, 45.0 against 42.2 s with the MP3, 30.2 against 28.7 s with
    the FLAC. The lowest free during the join of the update with nothing
    playing: 175,032 B against 180,876 B. After the FLAC an Opus opened
    its 128,023 B of buffers and played, 101 packets, 0 skipped, on both.
    In those runs `library.idx`'s save ended before the join.
  - **The save after the rejoin,** a second A/B (MEASURED 2026-11-06,
    both firmwares from S2's tip, `3461c41`; MOOD-FILTERS.md 9.6): each
    after a boot that rebuilt the library, a reset, `z`, `D`, then `gb`
    with nothing playing and no `gw` (not deferred), `D`, `Dc`, `D`. The
    largest free block joined after the update, before the save: 294,900
    against 327,668 B; after `library.idx`'s save and `Dc`: 180,212
    against 204,788 B. The save landed after Auto DJ's rejoin (in the
    control after the `D` that follows `gb`; with the words between the
    join and that `D`), so the drop is the save's layout, not the words,
    whose share there is −24,576 B: docs/AUTODJ.md 7.4 records 180,212 B
    for it on 2026-10-14, before any mood work. The control is under
    245,764 B too, so no redesign; a FLAC's 155,636 B still fits, and an
    Opus's 65,536 and 62,464 B blocks. Run B, without the words and after
    `gw`, read 221,172 B at the join while its walk still ran, 335,860 B
    after.
- **Nothing is read whole** into PSRAM by the walk, the scan or the
  compaction: their temporaries are fixed buffers (above), whatever the
  card holds.
- **AutoDJ's filter data** is the DJRF records' (bpm10, camelot,
  artistKey) only; random with filters is narrowed to it (2.13.4). A
  per-track filter block for every file would cost about 80 KB more (part
  7, U15). As built, one u32 word a row: the BPM rounded to a whole
  number, the Camelot code, the analysed and present bits, and the
  artistKey's low 16 bits (`autodj::filterWord()`).

**Levers, if L0 or L4 measure less** (part 7, U12, which the cap
answered):

| Lever | Saving |
|---|---|
| ~~No undo snapshot for queues over about 5,000 entries~~ | taken another way: the cap saves 0.36 MB against a whole-library queue of 20k and keeps the undo |
| File names kept on the card instead of in PSRAM (about 31 B per track) | 0.62 MB |
| `DurationBook` folded into the index | 0.04 MB |
| ~~AutoDJ at its compact layout~~ | taken: MPDJ v2's estimate, −0.16 to −0.17 MB, is the compact one (the v1 draft's range reached −0.33) |

The ceiling was about 25k tracks with a full queue (metascan section
6.2). Since the cap the queue no longer grows with the library; the
index, AutoDJ's maps and `DurationBook` do (about 100 B a track, 2 B
more with mood words): about 23k-27k tracks by the table above
(ESTIMATED, before the mood words), before the levers.

**Flash, IRAM, internal RAM** (metascan section 6.1): TagScan about 11.4
KB of code and 4.0 KB of rodata (MEASURED with the ESP32 toolchain), 0
IRAM, about 1 KB of stack per parse; the scan engine, the contract kit,
the builder and the UI about 10-20 KB (ESTIMATED); the sector-cache
wrapper 1-2 KB. The app is 2.3 MB in a 6.3 MB slot: flash is no
constraint. IRAM is untouched, and the `cache_guard` build check still
applies to any layout shift. (MEASURED at N10, 3.8: the glue and every
part it links added 76.2 KB of code and 16.7 KB of rodata, 472 B of
internal DRAM and no IRAM; the app is 2.48 MB, 41% of its slot.) The
mood filters' S0-S2 (MEASURED-HOST 2026-11-06, the core2 build against
main af72b50): flash 4,311,563 B to 4,318,451 B, +6,888 B (68.6 %, the
app 70 % of its slot), `MoodFilter` 1,476 B of code with no IRAM and no
allocation; RAM 58,480 B and IRAM 5,161 B left, both unchanged.

**Card time** at 20k (ESTIMATED): reading T's FOLD, RECS and STRS, about
3.9 MB, takes 2.3-3.3 s, only during a build; AutoDJ's join reads DJRF,
DJPH and STRS (0.36 MB) after each build, and there is no whole-file
check; an AutoDJ pick reads one 512-byte slot (about 3 ms with an MP3
playing, AUTODJ-INDEX.md 11.6). MEASURED on 2026-10-13 (19,410 rows): a
slot read p50 1.2-1.4 ms, at most 13-21 ms with an MP3 playing and 17 ms
with a FLAC; read ahead, one a loop pass, so 7,519 of 7,520 picks in a
2-hour soak read nothing (AUTODJ-INDEX.md 11.6; docs/AUTODJ.md).

### 3.6 What changes, file by file

| File | Change |
|---|---|
| New `lib/core/CardContract` (with `CardContainer`, `CardTags`, `CardManifest`, `CardAutoDj`; built in N1) | The contract kit: CRC-32, FNV-1a 64, qfp, FAT time and the skew rule; MSMF, MPTG, MPDJ and MSPD readers and writers (the device writes only MPTG; the writers serve the host tests and the future sync agent); the root election; `device.txt`; the canonical order; 2.4.3's structural checks. Its golden files are 2.17's, its vectors 2.18's. |
| New `lib/core` modules | `TagStore` (D, `tags.jnl`, `walk.jnl`, the streaming compaction, recovery, the cut-rename rule of 2.12.6); `CardWalk` (an `IDirLister`, the canonical sort with its passes, the digests, T's freshness, the skew, the merge); `SectorCache`; `TagScan` (the production port of the prototype, with part 5's rules); `ScanScheduler`; `LibraryBuilder` (the merge into `LibraryIndex`, part 5's votes, the streamed checks); `LibraryUpdate` (the boot decision and the update step as a state machine: built in N12, 3.9). Built in N10 (3.8): `LibraryBoot` (3.2.2's table), `CardRoot` (the root as the boot reads it) and `CardJobs` (the walk, the compaction and the scan, a step at a time). |
| `lib/core/LibraryIndex.{h,cpp}` | v6 records and the header's inputs; `begin(const Sizing&)` with exact counts; `addRecord(path, const TagView&)` next to `addFile()`; Stage A's votes and orders in `buildViews()` (a missing number sorts last, an artist's albums newest first); `readNames()` fills only the fields a record lacks; `kLoose` and the transfer-thumbnail flag; library roots (LIBR), if the vpath layout is chosen. `Load::Stale` no longer happens at boot. |
| `lib/core/TrackCatalog.{h,cpp}` | `title()` the tag's own string or the slice; `artist()` the track artist, else the album's line, else the folder artist; `album()` the display name; `durationHintMs()` the library's length; a one-slot overlay for the playing track's fresh tags (3.3.3). Built (N9, 3.7), with `albumArtist()` and `year()`; new `lib/core/LibraryText` holds the rows' texts. |
| `src/app/Library.{h,cpp}` | The boot decision (3.2.2) replaces `begin()`'s walk, `library.tmp` recovery and the build-at-boot marker included; `rebuild()` becomes the update step, driven by `LibraryUpdate`, its build a card-worker job; the save moves to the card worker; `report()` gains the scan state. Built (N10, 3.8): the boot, the build from the records, the save through 2.12.6's rule, `device.txt`, the overlay, the memory check and the marker; `rebuild()` builds from the records on the loop (the card worker's build and save are N12's). New `src/app/CardWorker` (the task) and `src/app/CardTasks` (its loop side). Built (N12, 3.9): the boot and the update step are `LibraryUpdate`'s, its build and its save card-worker steps; `index()` is nullptr behind the fence, the catalog answers Now Playing from a held copy; `rebuild()` is the flash's alone. |
| `src/app/QueueStore.cpp`, `lib/core/QueueModel` | `remap()` through `queue.txt` (flush, free, rebuild, re-read); the reads pre-size their sinks; `QueueModel::release()` and an exact-size trim. Built (N3). Then the cap of 5,000 entries (`kMaxEntries`, `room()`, `window()`; `queuetext::read()`'s window; the UI's toasts): built, QUEUE-MODES.md section 15. The remap in two halves around a build on the card worker (`queueremap::Carry`, `remapBegin()`/`remapFinish()`, the player fenced between): built (N12, 3.9). |
| `src/storage/LocalStorage.cpp` | A FatFs lister (`FILINFO`'s size and time); the sector-cache wrapper after `SD.begin()`; `forEachFile` stays for LittleFS and the console. Built (N10, 3.8): new `src/storage/CardFat` (the lister, N4's file interface over FatFs) and `src/storage/SectorDisk` (the wrapper), installed after the mount. |
| `src/ui/Thumbs.{h,cpp}` | The worker becomes the shared card worker (walk, scan and cover jobs); cover sources in 2.14.3's order, `/.mstream/thumbs` read-only (and `hasCover()` true for an album with the transfer-thumbnail flag); streamed JPEG input. Built (N10, 3.8). |
| `src/ui/LibraryPage.cpp`, `NowPlayingPage.cpp` | Direct `trackTitle()` reads move to the catalog; rows show a year subtitle, disc dividers and a track-artist subtitle; the status line. Go to artist and album keep the folder entities. Built (N9, 3.7); the status line's drawing too (N10, 3.8: `ui/Ui`, at the bottom of a Library page). |
| `lib/core/SleepTimer.cpp` | End of album tests `kLoose`, not an empty album name. Built (N9). |
| `src/spike/Spike.cpp`, new `src/app/TagConsole`, new `lib/core/TagText` | The console's `g` commands (3.3.6). Built (N9, 3.7); the card worker's jobs (`gr`, `gw`, `gb`, `gv`) are filled (N10, 3.8), with `gc` and `gl` (6.3.1). |
| `lib/core/IdlePolicy.{h,cpp}`, `src/main.cpp` | The `LibraryWrite` blocker; the journal flush at shutdown; the boot and `rebuildLibrary()`. Built (N7, N10): `LibraryWrite` during a compaction and the update step, the scan's chunk written at the idle power-off and the CPU speed's restart, the update step run when the card worker's jobs ask (3.8). |
| `lib/core/NvsLayout.h` | **No change** (`kCurrent` stays 2): the library's state lives on the card and moves with it. AutoDJ's on/off would be schema 3 (autodj research section 7), outside this plan. (Since then schema 3 is the UI's language, 0.10.0, and schema 4 Auto DJ's switch and settings, the `autodj` namespace, 0.11.0: ARCHITECTURE.md's NVS rules.) |
| `lib/core/OpusOpenCache` | **Unchanged:** keyed by path hash and size and checked at the open, so rebuilds don't touch it. |

### 3.7 As built (N9): the catalog, the UI and the texts

What the screens say comes from N2's index through `TrackCatalog` (a
track id) and `lib/core/LibraryText` (an artist, an album, a row), both
host-tested in `test_ui_library`; the firmware builds them and nothing is
flashed. Until N10 built the index from records, the firmware's index was
the walk's (paths alone) and every name read as before. What the code
decided where 3.6 and 5.4 left room:

- **An album's artist line** (`librarytext::albumArtist()`): the line its
  records elected when it has any (`kTagged`), else its artist's name. An
  album with no record keeps the artist folder's name as its stored line,
  while the artist itself may show the spelling its other albums' tags
  elected (the folder "Lantern Choir" shown "The Lantern Choir"): so an
  untagged album says what its artist row says. `TrackCatalog::artist()` is the
  track's own display, else that line; `albumArtist()` and `year()` are
  new; `durationHintMs()` gives the record's length in whole seconds (the
  index keeps no more), which PlaybackController hands the backend and
  the bar until the open measures it. A path-only track's hint stays 0,
  as before.
- **The overlay** (3.3.3) is `TrackCatalog::Overlay`, about 800 bytes its
  owner holds in PSRAM: one track's title, artist display (the list
  joined by 5.4's rule), album, year and length from a record as the
  builder reads it (`LibraryBuilder::viewOf()`), each cut to 255 bytes. A
  field the record lacks stays the index's. It is keyed by the track id
  *and* the index's `buildStamp()`, so a rebuild that renumbers the tracks
  ignores it without anyone clearing it; an artist folder's loose tracks
  keep no album and no year whatever it says (the next build would show
  them so). `namesVersion()` changes with every set and clear, and Now
  Playing draws its names again when it does. The scan's glue sets it for
  the playing track (N10, 3.8).
- **The rows** (`LibraryPage`, its texts in `librarytext`): an artist,
  "3 albums, 41 tracks" ("1 album, 1 track": the counts are singular when
  they are 1 now); the root's Albums, the album's line and year
  ("The Lantern Choir · 2001"); an artist's albums, newest first (N2's
  view), "2001 · 14 tracks"; an album's header, "Artist · 2001 · 14
  tracks"; a track, its title through the catalog (the overlay's for the
  playing track) and, under it, its own artist where it differs from the
  album's line (the builder stores none where it is the same), with its
  album after it on an artist's All tracks ("Guest · Album"). A cut text
  never ends mid-character. The A-Z rail, a row's letter and the jump
  grid key on `librarytext::railName()`, the sort key's sort name, which
  matches the index's buckets row for row on the tagged synthetic library
  (a test). The Folders view stays raw.
- **Disc dividers** (`librarytext::Discs`, the Album page's rows): an
  album whose highest disc is over 1 gets a "Disc N" row (Bold, the
  Library's accent, a hairline under it) before each disc's first track,
  "Disc 1" included; a divider is no control (no bar, no sheet, never
  tinted, no highlight under the finger and no tick: the list's
  `Source::pressable()`; 2026-10-08 review: a touch lit it and a tap
  ticked), and a track's number falls back to its place in the album, not
  its row. With records the tracks sort by disc first, so each disc is one
  run. A path-only album whose names give discs ("1-01", "2-01") gets them
  too: a visible change of this firmware on today's cards. One that sorts
  folder by folder with its discs interleaved (each subfolder a disc 1 and
  a disc 2) has a divider at each change, up to 64; past that, none at
  all. The page reads the album once when it opens (64 starts, about 400
  bytes in the page).
- **Now Playing**: the artist row is the catalog's (the track's), and
  "Unknown artist" (`uitext::kUnknownArtist`) when neither a tag nor a
  folder names one: the placeholder reworded, since a tagged track at the
  top of /music has a name now. The album row adds the year,
  "Album · 2001", when the whole fits its 190 px, else shows the album
  alone. The navigation menu's details name what Go to opens, the folder
  entities (the artist's and the album's shown names), no longer the
  catalog's, which are the track's own now.
- **The texts** (`UiText`, each width-tested with the firmware's fonts):
  the no-music state ("Put your albums in /music/Artist/Album/ (MP3, FLAC
  or Opus), then tap Try again.") and the no-card lines drop the file-name
  pattern ("01 - Title.mp3": tags name the tracks, and a name only where
  a file has none) and keep the folders, which still make the artists and
  the albums in Stage A; "Unknown artist"; "Disc %u"; and 3.3.6's status
  line and toasts ("Checking the card…", "Reading tags 1,234 / 19,410",
  "Updating library…", "The last transfer didn't finish", "Found 12 new
  tracks", "Library updated", "Library updates at next boot") with
  `librarytext::statusText()` and `foundText()`. The status line isn't
  drawn yet: nothing has a scan state to show until N10 and N12, which
  draw it across the list's width (304 px, Small, the room the test
  checks) and fire the toasts. The Output tab's Library row and its
  Rescan tags button (3.3.6) wait for the same. (N10 draws the line and
  fires the toasts, 3.8; N12 the Output tab's row, 3.9.)
- **SleepTimer**: End of album tests the album's `kLoose` flag, not its
  name: two album folders that share a tag name are two albums, one
  folder whose tracks disagree is one, and an artist folder's tagged
  loose tracks are still no album (`test_sleep_timer`).
- **The console** (3.3.6; `tagtext::parse()` for the argument,
  `app/TagConsole` on the loop task, about 30 KB of PSRAM while a command
  runs): `g` adds a line on where the names came from ("19,410 tracks:
  19,000 from the transfer's records, 400 from the device's, 10 by their
  paths (10 for the scan)") and the scan's state; `gs` reads D (its
  header, DHDR, its rows by status through DSTA), the journals' sizes, the
  root election and T's header (and whether it is the companion the root
  names), and `pending.bin`; `gt</music/...>` reads the file with TagScan
  now (its result, reads, bytes and time), D's and T's records of it, each
  file checked whole first (`mptg::check()`, seconds at 20k), the record a
  build would take (`LibraryBuilder::choose()` with D's row as the
  listing, DHDR's skew, and T counted as listing when D's walk wasn't at
  the root's commit), and the index's names for it. The file's FAT time is
  its `getLastWrite()` turned back by `gmtime()` (the VFS made it with
  `mktime()` and no time zone, which the firmware never sets).
  `gr`, `gr!`, `gw`, `gb` and `gv` are the card worker's jobs:
  `TagConsole::Jobs` hooks (and a `state` hook for the scan's line) that
  N10 and N12 fill through `Spike::tags()`; until then each says there is
  no worker and changes nothing. `g?` (anything else) lists them.
  **The mood words** (since the mood filters' S2, MOOD-FILTERS.md 9.6
  C7; the counting and the lines in `TagText`, host-tested): `g`'s PSRAM
  line adds `moods N` (the words' block, 3.4.3), its builder line `(N
  with moods)` beside the transfer's records, and a `[tags] moods:` line
  gives `gm`'s figures. `gt` adds a line on T's record's tail as its bytes
  stand, valid or not, with RECS's stride and the minor and what a reader
  makes of it (`[tags]   mood tail (records of 80 bytes, minor 1):
  03 42 50 11 4F 0E 4D 00, taken: 0xB333: ...`; 8 zero bytes "no server
  row", a tail 2.6.4 refuses "REFUSED", a stride under 80 "none"), and one
  on the index's word for the track (`[tags]   its mood word: ...`, with
  the word a build now would take when T's record is the pick and its
  word differs). `gm` prints the block and the coverage (`17,954 of
  19,413 tracks with a word (92.5 %), block 38,826 B`; with no block `no
  mood data: ...`). `gm<hex>` takes a filter's `q` (3.4.3) in 1-4 bare
  hex digits of either case and refuses one that isn't a filter (`gm800`);
  it prints the filter's groups and level, the tracks and the albums that
  fit (an album is one of the Albums list's, `albumsAZ()`), each pass's
  microseconds, and the first 8 of each, as `tools/synthtransfer.py
  --check --mood-filter` counts them off the card. Behind the update
  step's fence it says so and counts nothing (`Library::moodReport()`).
- **Proven on the host:** the rows and headers of a tagged library and of
  a path-only one (`test_library_rows_from_tags`, `_from_paths`), the
  dividers (`test_disc_dividers`), the catalog and its overlay
  (`test_catalog_names_and_overlay`), the rail on sort keys
  (`test_rail_follows_the_sort_keys`, 3,000 tagged synthetic tracks), the
  texts' widths (`test_library_texts_fit`), the console's parse, dumps
  (crafted and the corpus's `flac_full.flac` through TagScan) and sources
  (`test_console_*`), and End of album with tags
  (`test_album_ends_between_with_tags`).

### 3.8 As built (N10): the firmware glue

N1-N9's parts run on the device now: the boot of 3.2.2, the validation
walk, the compactions and the scan on one card worker under N7's
scheduler, the sector cache under FatFs, the transfer's thumbnails and
streamed covers, `device.txt`. Built for `core2` and `core2-dio` with every
guard, **not flashed**: nothing here has run on a Core2 yet (6.3's batch
measures it). The portable parts are host-tested in `test_card_jobs`
(lib/core `LibraryBoot`, `CardRoot`, `CardJobs`); the rest is glue in
src/. What the code decided where 3.2-3.4 left room:

- **The files.** `storage/CardFat` (FatFs itself: N4's `tagstore::Fs`
  and N5's lister, `cardjobs::Card`), `storage/SectorDisk` (the diskio
  wrapper), `app/CardWorker` (the task), `app/CardTasks` (its loop side:
  the scheduler, the steps, what follows them), `app/Library` (the boot,
  the build, the save), `ui/Thumbs` (covers as worker steps), and in
  lib/core `LibraryBoot` (3.2.2's table), `CardRoot` (the root as the boot
  reads it) and `CardJobs` (the walk, the compaction and the scan, a step
  at a time).
- **FatFs, not the VFS.** The SD library mounts its physical drive as
  FatFs's logical drive of the same number; the boot reads it from
  `SDFS::_pdrv` (protected: through a member pointer) and every path is
  that drive's (`"0:/music/Artist"`, `"0:/.player/tags.bin"`). A `FIL`
  (about 4.1 KB here), `FF_DIR` and `FILINFO` are PSRAM objects; the
  lister's are allocated once (3.3.1's one `FIL` per worker), `Fs::open()`
  makes one per open file. Reads and writes go to FatFs in pieces of 4 KB
  at most with a yield between, as `FileStream` does, so the decoder's
  reads of the playing file (the same volume lock) never wait long.
  `firstCluster()` is the open `FIL`'s `obj.sclust`; `rename()` is
  `f_rename`, which refuses an existing target, as N4 asks. The decoder,
  the queue and the thumbnails keep the VFS; both reach the same FatFs
  volume under its lock.
- **The boot** (`Library::begin()` on the card; the flash keeps today's
  signature walk): `cardroot::read()` (the election of 2.5.4, each root
  checked whole, then T's frame and header against its COMP entry: three
  small files read; LIBR's roots, at most 16, kept), `TagStore::open()`
  (its recovery), 2.12.6's `settle()` of `library.tmp` (whole when its
  header reads and its sum holds: it is loaded once to know), the marker,
  then `LibraryIndex::peek()` of `library.idx`'s header (a new portable
  call: the header alone, 312 bytes) and `libraryboot::decide()`.
  **Whether T was used isn't a hard input the boot compares**
  (`libraryboot::matches()`): a T whose sections fail at the build has the
  same identity at every boot and fails again, so asking "was T used" of
  the saved index would rebuild it at every boot; the load takes the saved
  inputs as they are. A saved walk signature (any index an older firmware
  saved) doesn't match: the first boot of this firmware builds (or walks)
  once. A load whose sum fails falls to the same table as unreadable.
  Each boot logs one line for the card ("T tags-0000002a.bin, generation
  42 ...; D present (N records, M journal chunks)") and one for the
  decision ("library.idx matches the card: load (its inputs are the
  card's) in N ms"), then "browsable N ms after the mount".
- **`device.txt`** is formatted from `devicetxt::current()` with the
  version less its "v" (`firmware=0.7.0-17-gcc3413b`), compared with the
  file byte for byte, and written through `device.tmp` and `replace()`
  only when it differs: a new firmware rewrites it once.
- **The build** (`Library::buildCard()`): the journals compacted first,
  then `LibraryBuilder` over T (when the root has one and this session
  hasn't found it bad) and D, opened as three files (the merge, DSTA's
  rows, DFLD's facts: each read front to back), D's skew only when its
  walk was at this commit, T listing (`transferLists`) until that walk,
  LIBR's roots, the index's trims in place (`heap_caps_realloc` as N2's
  shrink hook). No records at all: /music walked as before (the VFS
  walk), saved with the root's identity, every track Pending (the files
  are all unread: the scan's sources take the playing track, the queue
  and the Library tab's page first, and the status line counts them;
  2026-10-08 review: a walked index had none Pending, so a hand-filled
  card's first session read D's order alone and counted "N / N"); the
  decision line's time is the walk's. A T the boot's build left out (its
  stream failed a check) is bad for the session: the jobs leave it out
  too. A build whose compaction failed (a full card, a walk being written)
  reads `tags.bin` alone and saves `libraryboot::kJournalsLeftOut` as its
  journal sequence, which no store has: the next boot finds the index
  soft-stale and rebuilds it at its scan's end (review: it saved the
  journal's own sequence, claiming records it never read, so they stayed
  out of the index until something else asked for a build).
- **The sector cache's wrapper** (`storage/SectorDisk`, 3.2.4 and 3.2.7;
  its rules are lib/core `CachedDrive`, host-tested in `test_sector_cache`
  and under FatFs in `test_fat_model`): installed right after `SD.begin()`
  (the stock driver registered, the cache cleared, then
  `ff_diskio_register()` with the wrapper), before the audio starts;
  `probeCard()` mounts only to look and gets none. **FatFs's own remount
  clears it too:** with no card-detect, a card pulled or swapped while
  the player is on makes the SD driver's status say `STA_NOINIT`, and
  FatFs's next call mounts the volume again through `disk_initialize`,
  which clears the cache before the SD driver's init (2026-10-08 review:
  it didn't, so FatFs read the old card's boot sector, FAT and folders
  from the cache, and a write would have put them on the new card). **The
  clear alone doesn't make a swap safe** (2026-10-09, after the device
  run): it keeps the old card's sectors off the new one, but the
  player's own state stays the old card's (the index, the root and T's
  path, the store's D header, journal offsets and base CRC, the jobs, the
  queue), and FatFs would have let it write there: `tags.jnl` truncated
  or appended at the old card's offset, `queue.txt` replaced, an update
  step's `library.idx` saved with the old card's inputs. The card's guard
  (below) refuses all of it. `CTRL_TRIM` invalidates FatFs's range (its
  first and last sector)
  before the SD driver's ioctl, and on a nearly full card then points
  FatFs's next search for a free cluster at that range (3.2.4, "The hole
  hint"). The cache is one PSRAM block, allocated at
  the first mount (135,168 B), and the wrapper counts every read that
  reaches the SD driver (its sectors and its time), the cache on or off,
  and the mounts. **The device batch's switches:** `MSTREAM_SECTOR_CACHE=0`
  builds the stock driver alone; at runtime `gc0` turns it off (every call
  to the card, and a write drops the sectors it wrote from the cache),
  `gc1` on (it starts empty), `gc2` on with every hit read from the card
  again and compared (L1's soak: a difference is counted, the card's bytes
  returned, the sector dropped). A switch is taken at the next disk call,
  under FatFs's lock; a call reads it before it takes the clear asked with
  it (review: a call already under way could see the cache on before the
  clear and serve one sector written while it was off). Each prints the
  counts up to the switch, then they start again (review: they were
  printed after the reset was asked, not done, under "the counts start
  now"). The default is the spec's: on.
- **The SD driver** (`lib/SD`, 2026-10-09). The 2026-10-08 device run on
  N11's card (the 20k walk's `walk.jnl`, synced every 4 KB block) logged
  `sdCommand(): token error [13] 0x3` after a write, which failed it (the
  walk ended `Error::Sink`), twice more in later walks, and `crc error`
  twice (tried again by the driver, no harm); v0.7.0 barely writes, and
  never showed it. The R1 values are the card's busy line read mid-byte:
  arduino-esp32 3.3.12's `sdWait()` returned on the first byte that
  wasn't 0x00, and its writes deselected right after the data (or a
  multiple write's Stop Tran token) and sent CMD13 at once, so the status
  command could go to a card still programming, and the response loop
  took the busy's rising edge for the R1: 0x01 (a failed write with no
  line), 0x03 and 0x07 (token error), 0x0F to 0x7F (crc error).
  `test_sd_busy` models the line bit by bit and finds each. The fix is a
  copy of the framework's SD library in `lib/SD` (it comes before the
  framework's in PlatformIO's search; Apache-2.0, THIRD-PARTY-NOTICES.md)
  with `sd_diskio.cpp` patched, every change marked and listed in
  `lib/SD/README.md`: the card is ready after two bytes of 0xFF in a row
  (lib/core `SdBusy.h`); a single write waits out the block's programming
  before it deselects, a multiple write reads the Stop Tran's one byte
  and then waits out its busy; `ff_sd_status()` asks CMD13 again once
  after an R1 with an error bit before it says `STA_NOINIT` (which makes
  FatFs mount the volume again, every open file gone: the decoder's, the
  walk's), never after no answer (a pulled card's 300 ms of retries
  again). And as a belt, `CachedDrive` writes a refused write again once
  (the same sectors and bytes; the second try's select waits out the
  first's busy), before the cache or FatFs hears of a failure; the loop
  prints `[card] writes the card refused and took the second time: N;
  refused twice: M` when either count moves.
- **The card's guard** (2026-10-09; lib/core `CachedDrive`, host-tested in
  `test_sector_cache` and under FatFs in `test_fat_model`). `install()`
  keeps the mount's card: its size (the SD driver's, from its CSD), the
  CRC-32 of sector 0 and of its first partition's first sector (the FAT
  boot sector, whose volume serial a format takes from the clock; sector
  0 alone on a card with no partition table), read raw into the verify
  scratch, each read tried twice; logged as `[storage] the card's
  identity: ...`. FatFs's
  `disk_initialize` (`wInit()`), once the SD driver's init has a card
  answering, reads the slot's card's and compares (`remounted()`): not the
  same, or either unreadable, and the card is **foreign** until a restart
  (whatever comes back after, the first card included). A size of 0 is the
  driver's CMD9 failing, which says nothing of the card: the two sectors
  tell. From then the
  wrapper's status adds `STA_PROTECT`, so FatFs refuses every write-mode
  open, unlink, mkdir and rename with `FR_WRITE_PROTECTED` before it
  writes, the call that found the card included (a remount is always
  some call's: the scan's create of `tags.jnl` would be it), and a write
  that reaches the wrapper anyway is `RES_WRPRT`; files opened before the
  remount are gone (FatFs's volume id changed). The loop polls it
  (`main.cpp`'s `stepCardGuard()`, before the queue's save each pass):
  another card holds the card jobs and the queue's saves, toasts "Another
  card: restarting", logs `[card] ANOTHER CARD in the slot (...)` and
  restarts 1.2 s later through `restartAtMs` (Try again's path; an identity
  that couldn't be read says nothing of another card: "Card back:
  restarting" and `[card] the card's identity couldn't be read at a remount
  (...)`, the same restart); the boot
  reads that card's root, records, `library.idx` and `queue.txt`. Every
  restart through `restartAtMs` (and the console's forget) waits for the
  card worker's step under way first, at most 5 s (the guard holds new
  ones), then restarts with the SPI bus held (`restartNow()`,
  `PowerSettings::restart()`; the 2026-10-09 review): a CPU reset doesn't
  cut the card's power, and a transfer the reset cut mid-block (the
  worker preempted by the loop inside the SD driver: "Card back" is
  chosen when a step is under way) would leave the card in its data
  phase, where the next boot's CMD0 may be taken as data. The
  Opus cache's save and a cover's card copy aren't held: FatFs refuses
  them. The same card answering again (pulled and put back, or a remount
  after a status the card failed twice): with nothing under way (the
  worker idle, no walk, no compaction, no update step) its records are
  opened again (`TagStore::open()`) and the jobs begun again
  (`CardTasks::begin()`, which runs `Jobs::begin()` as `CardJobs.h`
  asks after a remount): `[card] the card answered again (the same
  card): its records opened again ...`. A read of them the card fails
  there (`TagStore::readFailed()`, 3.2.2) leaves the jobs off until the
  next boot: begun on what it left, they would start the records over; and
  asked again at the next remount, on a card silent past its init such a
  read would ask at every pass (`docs/AUTODJ.md` 6.6). The session's scan and update
  state is kept through it (the 2026-10-09 review: `begin()` took the
  boot's `softStale()` and the records' mark again, so an update step
  this session had run was asked again at the scan's end, and records the
  scan appended before the remount, or a walk's changes, asked none);
  with something under way, the
  queue saved, "Card back: restarting" and a restart (which waits for a flush that works, 30 s
  at most: the restart's wait, below). What the guard
  can't tell: two cards alike in all three (a sector-for-sector clone)
  are one card to it, and a card written on a PC while out of the player
  keeps its identity (its records are read again; the index in RAM is the
  boot's until the next update step or boot). With no wrapper (no PSRAM
  for the cache, or `MSTREAM_SECTOR_CACHE=0`) there is no guard, and the
  boot's line says so. No identity at the mount (both reads failed): any
  remount restarts, and counts (the breaker, below).
- **The look after a fault** (2026-11-02; `CachedDrive::lookAfterFault()`,
  host-tested in `test_sector_cache` and under FatFs in `test_fat_model`).
  A command with no answer sets the SD driver's mark, and FatFs's next call
  mounts the volume again, every open file gone; with a job under way the
  guard restarted, so a sector that never answers, read at every boot,
  restarted at every boot. But FatFs asks `disk_status` at the start of every
  call, so a card that was out is always first seen by a status with no
  answer, which goes to the remount and the guard as ever. (The one reader
  outside FatFs, `@count`'s `Volume::read()`, asks it first for that reason:
  `cardspace::stepCount()`; with no status, a card written on a PC went
  unread and its files were overwritten at the next write.) A read or a
  write that fails inside a call whose status the card has just answered
  can't be a card that went to a PC, so the answer is sought there, under
  the volume's lock, with no clock. CMD13: R1 0 and no mark is that read's
  own fault (a CRC, no data token), FatFs's to report. Else the driver's
  init, which does nothing when no mark was set (a select timeout, an R1
  error: no CMD0 to a card that may be programming). It fails: the mark
  stands, and the remount and the guard act as ever. It works: the identity.
  The same card: counted (`Guard::kept`, `gc`'s "no answers it came back
  from", `[card] a command got no answer, and the card was back at
  once ...` once in 5 s at most), no remount, every open file and the cache
  kept, and a read asked once more in that call (the second try, below):
  FatFs hears that read's error only when that fails too, a write's at once. Another, or unreadable: the
  wrapper's status says `STA_NOINIT` (`remountDue()`), and FatFs's remount
  gives the verdict. `install()` asks for the mount's identity 8 times, 500 ms
  apart (4 s on a card that refuses, 8 s of inits on a silent one, about 13 s on one
  holding DO low), the driver's init before each ask, so a read of the mount's that left the card
  busy or with no answer (FSINFO's, which FatFs does without) no longer makes
  "another card" at every boot, when the card is back in that time. Only a card
  with a fault pays; a dead one's setup grows to about 38 s at each boot. Nothing
  changes in `lib/SD`, nor on a card with no failed read. **Costs:** a failed
  read pays a CMD13 and an init in its own disk call, on whichever task read
  (the decoder's 16 KB stack, the worker's 7.5 KB, the loop's 8 KB) and under the
  volume's lock: about 45 ms on top of the driver's 300 ms of retries on the rig, 53-67 ms on
  a card (the device check below). A re-seat inside one
  failing call, under about a second, is kept, and the cache with it: no PC can have
  written the card in that time, and the identity catches a swap. A lasting bad sector
  under the playing file still ends that track; a one-off the look keeps no longer
  does (the second try). FatFs keeps a failed read's
  error on the `FIL`, so a reader that goes on opens the file again (`AutoDj`'s
  `refreshFile()`, `docs/AUTODJ.md` 6.6).
- **The second try** (2026-11-05; `CachedDrive::afterRead()`, host-tested in `test_sector_cache` and
  under FatFs in `test_fat_model`). The device check below found a read the look keeps ending the
  track under the decoder: the card fine, and that read's error taken for the file's end. So such a
  read is asked once more, in the same disk call, and once only. It is sound there. The look has just
  put the card through its init and found the mount's card, by its size and both sectors' CRCs. The
  driver's own three tries all came before that init, which is what brings back a card that stopped
  answering, so this is the first try with a chance. The volume's lock is held from the first try to
  the second, so nothing wrote the card between, and the cache holds no byte the card doesn't. And the
  bytes come with the card's CRC16, as any read's do. A one-off then heals for every reader, FatFs never
  hearing of it: the decoder's track plays on, a cover shows, the walk, the scan and the compaction go
  on, Auto DJ's slot reads. Counted (`CachedDrive::healed()`, never reset: `gc`'s "reads asked once
  more read", the kept line's "of them reads that worked when asked once more"). Only after a look
  that kept the card: a read the card answered (a CRC, an R1 error, no data token: the driver's tries
  were for those, so a no-token read keeps its 1.5 s, not 3), one that left it silent, another card or
  an identity the look couldn't read, a remount owed, a foreign session, no link or nothing armed: read
  once, as before. Not a write: its two tries (`sdbusy::kWriteTries`) and the window's and the saver's
  rules stand as they were. The second try's failure has its own look. Kept again: FatFs's error, and
  `kept` counts it (a lasting sector's read counts 2). Silent: one silence for that read, as a first
  try's would be, so the stop's 4 and too silent's 12 count the same reads and silences as before,
  never two for one read. A read the second try reads is a read that works, and its count in the stop
  goes. A loop in `read()`, not a call: the second read and its look run at the first one's depth. The
  core2 build's frames on that path (`-fstack-usage`) are the same before and after: `wRead()` 32 B,
  `CachedDrive::read()` 48, `afterRead()` 32, `lookAfterFault()` 80, `readIdentity()` 48 and its
  lambda 32, `Card::read()` 32. So the worker's worst path, a read failing inside the compaction's
  reopen of D with the identity's lines inside the look, keeps its 2,288-2,652 B ((6) below, MEASURED
  before; not run again). 8 B more of internal RAM (`.bss`); `.iram0.text` unchanged at 124,883 B.
  **Costs** (ESTIMATED; not run on a device): a one-off pays a read more, a millisecond, on the look's
  ~360 ms. A sector that keeps getting no answer pays a second round of the driver's 3 × 100 ms and a
  second look at each read of it: about 710-730 ms under the volume's lock, where it was 355-365 ms.
  What that does to the device check's rows: after its Found list.
- **The read stop** (2026-11-03; `CachedDrive::readStopped()`, `test_sector_cache`). The
  look ends a restart, not a repeat. A reader's own count starts over at a remount or the next
  track (Auto DJ's joins, the waveform bar's reads), the jobs begin again at a remount, and on a
  card silent past its init each such read makes that remount, with a cut in whatever plays. So the
  wrapper keeps the last 8 reads (first sector and count) whose look found the card silent (its init
  failed, or it said yes and the identity after it couldn't be read: a select that timed out leaves no
  mark, so the init does nothing): one that has done so 4 times, no read of it working between, isn't
  asked of the card again until 5 minutes after the last. It fails at once, with no look; then it is
  asked once, and so on. A read that
  works, a write over the sector (a card may remap it), a card put back or a restart ends that; the
  remount the read's own fault makes doesn't, since every such loop goes through one. No reader's own
  count has to know: the join's bound, the scan's rest, a compaction begun again at each remount and
  the waveform bar each come to about 4 reads of the sector and as many cuts, then none.
  Only such reads count. A read that fails with the card answering (a CRC, an R1 error, no data
  token), or that the look keeps (both its tries), costs a moment and no cut, and is asked every time: its reader's
  tries and waits are for a glitch, and a sector every reader shares (the root's, `/.mstream`'s,
  `/.player`'s) takes 4 failed reads within milliseconds, each FatFs call reading it again: the VFS's
  `exists()` alone is 3. (The first version counted them. On the rig a 5 ms fault there lost the
  session its library, jobs, Auto DJ and waveform bar, and one after a re-seat ran the queue out.)
  One silence is one count: a call of FatFs's that goes on past what it does without (FSINFO's read,
  the second FAT's write) with the mark standing reaches no card, and neither that read's sector nor
  the count hears of it. If one of those looks finds the card back, no remount comes of the silence and
  nothing was cut, so it counts for nothing. (**Cost:** a second FAT silent 1.2-2 s holds the volume's lock 3-4 s
  at every save for the session, with no count to end it: on the rig at most 13.7 s of silence in 9 breaks
  in 10 minutes, at an edit a minute, against writes going off after two saves.) A card put back is a remount with no such look since the card
  last answered a read, the first anyone saw of it being a status: every stop is asked again. (A read
  that works in the call that owes a remount isn't that answer: a mount going on past FSINFO's read
  counts each time, and the stop comes.) `gc`: "reads not asked of
  it". **Costs:** a sector of this kind that
  mends by itself, unwritten and with no re-seat, goes unread for up to 5 minutes, and a reader whose
  tries are over by then (Auto DJ's and the waveform bar's, 42 s; the walk's, 120 s) doesn't ask
  again until a remount, `Dc` or the next boot. A stop on a folder's sector fails every track's
  open under it at once, so a queue runs to its end, as under any lasting failure there
  (`docs/QUEUE-MODES.md` 16.5). A re-seat before the card has answered a read since a silent look, however
  long after it, is that look's own remount and leaves the stops; a second re-seat, or the 5 minutes, ends them.
  A lasting no-token sector holds the loop 1.5 s a read, as it always did, for as long as something
  asks: the root's, about 53 s of setup, then passes of up to 16 s until the tries and the queue end; a
  long press on one under DJPH, until two have failed (`docs/AUTODJ.md` 6.6); `/.player`'s directory, at
  each try of the queue's save and the Opus record's, which wait twice as long each time, up to 5 minutes.
  About 200 B of internal RAM.
- **Too silent** (2026-11-03; `CachedDrive::tooSilent()`). The stop holds a read, 8 at most. Reads
  that move on get past it: 9 bad Pending files evict one another for ever, and a band of bad sectors
  under the index's or the waveform file's slots is a new sector a track. So 12 silent faults
  (`kTooSilentAfter`, three sectors' worth), whichever reads or writes they were, since the boot or the last
  card put back, and the readers a session can do without stop until a restart. At the next
  remount the card jobs are held (`Library::holdCardJobs()`, the status's words), an open Auto DJ file goes
  Absent (`docs/AUTODJ.md` 6.6) and the waveform bar to plain lines; no cover is read, placeholders
  showing. Playing goes on: a cut in a track's own read ends only that track. **Cost:** 12 such cuts
  over a long session, however far apart, do the same; 3 bad Pending files or more leave the rest of a
  scan unread at every boot; a read that works and leaves the card silent past an init has no stop and no
  count, a status seeing it first (the table's FSINFO row); a session foreign since a remount, up only because the boot holds the card jobs
  (the breaker's), has no look but the same stop and the same count; the only words on screen are Rescan's, which say "at startup" of a hold
  that came later. A write that leaves the card silent, no look ending it, has a bound of its own, 4 and
  writes off: its reader, the queue's save, has no other. No more than that of its retry's wait: every open
  still works.
- **FatFs's window** (2026-11-03; `CachedDrive::windowFailed()`, `wWrite()`, `test_fat_model`).
  FatFs keeps one sector of FAT or a directory in `FATFS::win`, and writes it back before it moves
  to another. A write that fails leaves it dirty, so every later move fails with no read: one
  sector that won't take a write stops every open on the volume until a remount drops it. A refusal
  with no mark (an R1 error, a data response) has always done that; a no-answer's mark brought
  a remount, which the look took away. The wrapper can tell that write (the bytes are the window,
  dirty, at that sector). The first failure stands: FatFs writes it again at its next move, and a
  one-off keeps its update, no remount. The same sector again, no write of it taken between:
  `remountDue()`: FatFs's remount drops the window, and what was open goes with it (a file left open
  could go on to write a directory entry over clusters the FAT doesn't have); the guard acts as at
  any remount. The second such remount: no more writes this session (`writesOff()`, `STA_PROTECT`
  as for another card, `[card] writes kept failing ...`), so
  no more remounts for them: the queue's saves and the jobs fail softly, reading and playing go
  on, and a restart asks again. Writes go off the same way for 4 writes of any sector that left the
  card silent (Too silent, above). (Until a read-mode call mounts, each write-mode call counts a remount
  and clears the cache: FatFs takes the status for a mount's, and refuses before it mounts. The guard's
  own open may be the one that does, and takes no restart for it.) FSINFO and the second FAT's copy,
  which FatFs does without, count for nothing.
- **A queue's save that fails at its close** (2026-11-03; `QueueStore::commitTemp()`). `File::close()`
  says nothing, and stdio holds up to 4 KB past the flush, so the file's last bytes, its FAT chain and
  its size reach the card in a call no one can ask. One that failed left `queue.tmp` empty, the save
  removed `queue.txt`, renamed the empty file over it and told the saver it worked: no retry, and the
  next boot had no queue. (So it was at b2f47ca.) The card is asked now, the file's size against what the
  sink took, before the last good file goes. And a rename that fails with `queue.txt` gone (the window's
  second failure can land between the two) keeps `queue.tmp`, which the boot's `restore()` reads. The
  next save, and a boot's first, gives such a `queue.tmp` the name `queue.txt` first: its own open would
  empty it before anything new is safe, and hand FatFs the same clusters back. (3.2.2's **The queue's
  file** has what these became since: the size asked of FatFs, a whole `queue.tmp` kept and settled first,
  one that isn't whole removed, and the cut-rename rule. The boot's first save still does this.) A flush behind the
  update's fence that the card refused says so now, the queue being text in PSRAM until the fence
  comes down. A failed save tries again 10 s on, then twice as long each time, up to 5 minutes, and
  says the wait; one that works, or the card coming back (a remount 10 s or more after a mount that
  found nothing answering: `CachedDrive::cardBacks()`, `QueueSaver::cardBack()`), starts that over: once
  for a run of failures. (Not any remount: a save's own, or a window's, set up the next try at once on the
  rig, the save 99% of the loop. A card silent 10 s after each read that worked looks out every time, and a
  save's own retry can be that remount, nothing else reading: hence the once.)
  **Cost:** a fault that ends with no such remount leaves edits, the position and the resume point unsaved
  for what is left of the wait, up to 5 minutes, against a hard cut (an orderly stop flushes: no wait). A re-seat
  under about 12 s, or with nothing asking the card while it was out, is one; so is any pull once a run's card back
  has been taken, a false one included. With the read stop under the save (its sector silent 4 times, 36-46 s on with
  nothing else reading), a try or a flush in its 5 minutes fails at once, and the wait after that try still runs:
  on the rig saved 644 s after the edit, against 72 s with no card back at all.
- **The breaker** (2026-11-02; `lib/core/CardBreaker.h`, `test_card_breaker`):
  the backstop for a restart the look can't end, whatever brings it (what ends in
  no restart it never sees: the read stop's). Three words
  in RTC slow memory (`RTC_NOINIT_ATTR`: magic, restarts, check), which
  outlive `esp_restart()`, not a power-on. Counted: the guard's "Card back"
  restart, and "another card" when either identity couldn't be read. Cleared:
  a reset other than `ESP_RST_SW`, a bad check, another card with its identity
  read, and 30 minutes of a session. At a count of 2 the next boot holds the card
  jobs (`Library::holdCardJobs()`), logs `[card] the guard restarted 2 times in
  a row: ...` and shows "Card read failed at startup: restart to try again" for
  6 s. The hold is that boot's alone: a power-on, or any restart from the held
  session, asks again. A held boot doesn't restart for an unreadable identity;
  its writes stay refused. **Costs:** two real re-seats under jobs within 30
  minutes give one session without jobs, and a lasting fault of the kinds below
  replays 2 restarts a power-on. A held boot foreign for an identity it couldn't read stays so,
  whatever comes back: another card put in later isn't noticed, its writes refused and the old
  library showing, until a restart.
- **The card hold** (2026-11-05, after the device check; `PlaybackController`'s, host-tested in
  `test_playback`; `CachedDrive::mountCardOut()`, `test_sector_cache`). The check's pull ran the queue
  out: with the card out every open fails, about 2 s an entry, each a failure (counted, a toast, a
  mark on its row), until every entry had failed, and the queue's next save kept that as the place:
  a 25 s pull ended a 12-track album. Now a track that fails to start while the mount's card is out
  (`mountCardOut()`: FatFs's last mount found no card answering, and none has since, `mountFailed()`
  setting it and `remounted()` clearing it, whichever card answers; or another card answered,
  `foreign()`, which lasts until the guard's restart for it), with no reason of its own (no refused
  rate, none of the backend's words), isn't counted and nothing moves on: the entry stays current
  and Playing, the backend holding nothing, its start point put back (a resume point's second and
  anchor, a seek's), and it is started again 2 s later, then 4, 8 and 16, then every 30 s, or at
  once once the card answers someone else's mount. Each try's open is FatFs's next mount, so the
  card put back plays that entry from where it would have started, and the queue goes on. A try
  that fails with the card answering, or any failure with a reason of its own, is the track's:
  skipped and named as ever, so a track that really can't play isn't hidden. Still out 2 minutes
  after the hold began (a last try then): paused, cued at that entry, the place and the start
  point kept; nothing starts by itself after that, and Play asks again. A pause, a skip, a Play, a
  seek or an edit ends the hold (a start that fails with the card still out holds again, from 2 s);
  a wait for the headphones takes over from it. A pause or a stop while a try opens leaves the
  entry at the second it asked for, the backend holding nothing, so Play starts it afresh rather
  than resuming a request that failed, which with the card back would count against the track
  (review: it did, and the resume point went); so does a pause under the first open after a pull. One toast a hold: "Still no card: is it all the
  way in?" (`card.none_still`, the no-card screen's: no new text). The log: `[queue] the card is
  out: N of M holds there, not skipped ...`, a line a try, then `[queue] the card answered: N of M
  plays on` or `... paused at N of M; Play tries again`. The resume point the saver reads stays the
  same through the tries, so NVS isn't cleared and written again at each. **Costs:** each try with
  the card still out is a failed open, 1-2 s of the driver's tries on the decoder's task with the
  SPI bus the panel shares held: at most 7 in the 2 minutes (at about 2, 6, 14, 30, 60, 90 and
  120 s), against one an entry before. A put-back is noticed at the next try, up to 30 s late near
  the end, or at once when something else asks the card first. Sound can start by itself up to 2
  minutes after it stopped: a silence the listener didn't make (past that, Play). The track a pull
  cuts mid-way still ends where its read failed (the backend takes that read's error for the
  file's end: Found, below), so the hold is at the entry after it. While it holds the player is
  Playing with no sound, so the idle power-off waits up to 2 minutes more. A track whose own
  failure meets the card out is held until the card answers, then skipped. A read the read stop
  refuses fails with the card answering: no hold, a queue under such a folder runs on as before.
  No change without the wrapper, or with the music on the flash. The rig's table below was
  measured before the hold.
- **The restart's wait for the queue's flush** (2026-11-05, after the device check; lib/core
  `RestartWait`, host-tested in `test_card_breaker`; `main.cpp`'s `stepRestartWait()`). The same
  card back under a job flushed the queue once and restarted 1.2 s later whatever that did; with
  the card silent again the flush failed and the edits since the last save were gone (Found,
  below). Now: a flush that works, the restart 1.2 s on, as before; one that fails, tried again on
  the queue saver's own backoff (`QueueSaver::lastWaitMs()`: 10 s, then 20 s), so the card is
  asked no more often than the saver would ask it, and 30 s after the guard's decision a last try,
  then the restart whatever it did. A restart that comes once the guard's toast has gone says
  "Card back: restarting" again first. No flush can work (writes off, another card put in since,
  the queue text in PSRAM behind an update step's fence): the restart as before. An edit made
  after a flush that worked is flushed once more just before the restart (as the CPU speed's
  restart does). The breaker counts the restart when the guard decides it, as before
  (`CardBreaker.h` unchanged), and its 30-minute calm doesn't clear the count while a counted
  restart waits. Logs: `[card] the queue not saved: the restart waits for a flush that works, the
  next in N s, at most 30 s`, then `[card] the queue saved N s after the card came back (flush K):
  restarting` or `[card] restarting with the queue unsaved after K flushes in N s: queue.txt keeps
  the last one saved`. **Costs:** the restart can come about 32 s after "Card back: restarting"
  rather than 1.2 s, the card jobs and the queue's own saves held meanwhile (`cardHeld`), playing
  going on. Each failed flush stalls the loop with the card silent, a second or two, maybe a cut:
  at most 3 (at 0, 10 and 30 s). Each also counts in the saver, whose next wait doubles and whose
  line names that wait; the restart forgets both. A card silent past 30 s still loses the edits,
  30 s later. The guard's other restarts (another card; an identity it couldn't read) don't wait:
  writes are refused there. Rescan's restart (`rescanLibrary()`) flushes once the same way and
  isn't changed. While the restart waits it counts as a restart under way though its time isn't
  set yet (`powerchoice::restartAsked()`'s `guardWaits`, `test_power_choices`): the format's
  question isn't shown and its answer isn't taken (`@err 4 format busy`, docs/HOST-STATUS.md),
  which would otherwise race it, the listener told "formatting" and the boot formatting nothing.
- **What such a card does** (MEASURED on a host rig, not in the tree: the real
  `sd_diskio.cpp`, `SectorDisk.cpp`, `Library`, `CardTasks`, `AutoDj`, `Waves` and FatFs
  over a byte-level model of a card; a sector with no answer unless it says
  otherwise, restarts over 4 boots of 120 s; the device check below says which rows a Core2 has run):

  | The sector | Before | Now | The listener |
  |---|---|---|---|
  | The Auto DJ index's first | RRRR | .... | Tries at 2, 10 and 30 s, then random picks and a line. Normal once mended |
  | All but sector 0, the boot sector and FSINFO | RRRR | .... | About 9 s of setup, no library, jobs held. Nothing lost once mended |
  | A listing | RRRR | .... | The walk fails, again at 60 s, twice at most. The library as saved; that folder's tracks can't open |
  | A Pending file's | RRRR | .... | The others read and the library updated. That file keeps its path name and is tried once a boot |
  | `tags.bin`'s head | RRRR | .... | Jobs held, `library.idx` loaded, D untouched, Rescan says why. No new tracks until mended |
  | `tags.bin`'s middle | RRRR | .... | The walk fails, D as it was, the library as saved |
  | `tags.jnl` | RRRR | .... | Those files read again, D rebuilt: heals (3.2.2) |
  | T's body, with a new file | R... | .... | The old library kept; the new file not shown until mended |
  | A new T's body | RRRR | .... | The old library with its names, jobs held |
  | A cover, the waveform file's header | RRRR | .... | A placeholder, or plain lines after 2 reads a track. Jobs run |
  | Once, under a compaction or a build | R.. | ... | The job fails softly |
  | FSINFO | another card, every boot | .. | Normal |
  | FSINFO's read at the mount: DO low 2.5-5 s, or R1 errors 1-3 s | RRRR | .... | Setup 1.5-6 s, 6 tracks: `install()` asks until the identity reads. DO low to 12 s the same |
  | FSINFO's read at a re-seat: DO low 2-2.5 s, a track playing, 500 s | no end | 5 remounts, 2 cuts, 488 s of sound | The read stop holds: no read that works in that call clears the note |
  | FSINFO's read works, then no answer for 1.2-8 s, each time, met at a re-seat | no end | no end: 34-129 remounts in 300 s, no track plays until a restart | A status sees it first, no look: no stop, no count. Rare, and a guess at a card |
  | A second FAT's write silent 1.2-2 s, an edit every 30 s | RRRR | 20 saves of 20, no cut | The cost is in the read stop's words |
  | A foreign held boot (the breaker's), an Auto DJ band DO low 5 s, 300 s | RRRR | 39 remounts, 7 cuts, 220.6 s of sound | The same stop and count; a waveform band 216 s |
  | A re-seat with nothing playing and the queue quiet, under the walk or with one asked | R.. | R.. | One restart at the walk or its retry, the queue saved |
  | The same under the scan, a build or a save | ... | R.. | One restart at the rest's retry or the next job's step. (Before: no remount at all that session) |
  | A re-seat some other call reaches first: a track playing, a queue's save, a scan's chunk waiting; a compaction that failed on the pull (no retry) | ... | ... | The records opened again, the jobs begun again, no restart: a file added on a PC waits for the next boot, unless a walk was owed |
  | A re-seat under a job's step, at every boot | RRRRRR | RR.RR. | One held session (each dot), then a power-on |
  | Silent past its init (2 s), a job's step taking it | RRRR | RR.R | Bounded; with no job's step under it (a compaction or the rest that failed, a held session), no restart and about 4 cuts: the read stop |
  | DO low for 2-3.7 s after the read, every read of it (the select times out, the init says yes, the identity can't be read) | RRRR | as silent past its init | One Auto DJ band: 12 cuts, 245 s of sound in 260 s |
  | DO low until CMD0 | RRRR | RR.R | Bounded; the held session a dead card until a power-off. Setup about 38 s a boot, `install()`'s 14 s in it |
  | A lasting refusal of a write to a sector of FAT or a directory, a job writing there | RRRR | RR.RR. | Every open works: a remount at the second failure; a held session's writes go off after two; playing goes on. Nothing lost once mended |
  | The same with no job writing there: the queue's saves | .... and a cut at each try | .... | A cut or two, then the saves fail softly. Every open works |
  | A pull around Auto DJ's reads, 5-90 s | joined | joined | The maps kept; the file reopened at the remount |
  | A slot's sector, read ahead | one read, the FIL's error after | two | That row out of the anchors until a remount or `Dc` |
  | T's body with Pending tracks in `library.idx` (a save between) | one step: no library for the session (a CRC mismatch: D alone saved over it) | at most two steps a session | The last `library.idx` back each time; a Rescan, a walk's changes, `gb` or g0 ask again, once each |
  | A band silent past its init (2 s), every slot of the Auto DJ index, 40 rows | 125 cuts in 300 s | 12 cuts | Then picks by id until a restart: too silent. Over one row's sector, 4 cuts |
  | The same under 9 or more Pending files, a track playing | no end | 12 cuts | Then no jobs until a restart. 1 or 2 files: 4 cuts each, and the library updated |
  | A sector of a free cluster that leaves the card silent at a write, the queue's save on it | a cut every 10 s, no end | 4 cuts | Then no more writes this session: the saves fail softly |
  | A write of the queue's save refused once, in its close; or a FAT sector of the old `queue.txt` alone, for good | `queue.txt` empty, or both files gone | as before the save, or `queue.tmp` whole | The save says it failed, and tries again 10 s on, then at twice the wait |
  | The first save on a card with no `queue.txt`, a data sector of its cluster refusing writes | `queue.txt` empty, whole at the next | whole at the retry | The `queue.tmp` that isn't whole is removed (3.2.2), and FatFs moves on from its cluster |
  | A fresh card's first free cluster refusing a write, no `/.player` yet | a lost cluster, whole at boot 2 | whole at boot 1 | `stateDir()` asks until a mkdir works; a read that failed asks at the next boot |
  | A pull of 25-700 s, an edit waiting, a track playing or a Play at the put-back | a try every 10 s | saved 0-1.1 s after the put-back | `cardBack()`. Nothing reading until the save's own try: up to 212 s |
  | A re-seat under about 12 s, a track playing | a try every 10 s | at most 8.8 s after it; after a long failure up to 210 s | The signal needs a mount that failed 10 s before the remount |
  | A window sector refusing writes for 2-12 s, a save under it | not measured | 1 failure, 9 saves, next boot whole | Over 12 s: writes off at 12 s |
  | `/.player`'s directory: a read works, then no answer for 2-8 s, each time, an edit waiting, nothing playing, 900 s | not measured | 10 tries, 3-5% of the loop, passes of up to 4.7 s | With no card back 7 tries. A status sees it first, no look, no stop, no count |
  | The same for 11-30 s, a track playing | not measured | 154-239 s of sound in 300 s, 5-6 remounts | With no card back 182-260 s; the saver's once is the bound. 3-10 s: no difference. Rare, and a guess at a card |

  Sweeps, one sector at a time, over three card states. 225 sectors read: 0 restarts
  (before, 147 of the 225 restarted at every boot), but for sector 0 and the boot sector,
  which no boot mounts past. 71 written: 0 restarts for FSINFO, the second FAT and all that a session
  writes; a sector of FAT or a directory with a job writing there, 4 of the 71, RR.RR. Hung until
  CMD0 after the read that worked, 9 of 225 restart, 2 a power-on: the status sees it, not
  the look. Random re-seats, out 0.1-40 s under anything, the model's queue saving every 30 s: 458
  of 460 end as before (81 restart, 379 don't), and the other two in the same library. **What this model
  may flatter:** a sector tied to "no R1" is a guess; a real bad sector more often answers R1 and
  then gives no data token, which never needed the look, only the read-fault rules of 3.2.2.
  An init costs about 45 ms in it, and every other command works. Its queue saves
  every 30 s unless told not to, where the firmware saves after an edit: such a save is the first
  call after a put-back, so the table's re-seats ran with a quiet queue (`NO_SAVES`). Its worker runs a
  step whole within a pass, so a remount lands under a step more rarely than on a device. Its bad
  sector stays bad through a write it took, which flash shouldn't.
- **Device check** (2026-11-04: a Core2 v1.3 and the spare 32 GB card of 3.2.2, never the music card: T with no records, an Auto DJ index of 19,410 rows, and a waveform index of 100 rows put there for the check and taken off. Temporary builds: this tree and a switch inside `sdCommand()`, no command reaching the card, so the driver's own waits, log lines and mark run and all that follows is real traffic with a card that stayed healthy; for writes too. Plays in silent test mode, but for about 8 minutes on the speaker after restarts, which don't keep it.) About 210 boots; every one of the logs' 203 resets asked for or the guard's, and no crash but the panic asked for, by independent readers of the logs as well. MEASURED, no R1 unless it says:

  | Item | Failing | On the device |
  |---|---|---|
  | (1) | Nothing | Boot, walk 21.5 s, scan, compaction 20.9 s, update step, save, Auto DJ rejoined: `gc`'s no answers 0, reads not asked 0, no new lines |
  | (2) | The Auto DJ index's first sector, a track playing, 5 boots | No restart, no cut, 0 underruns, passes of up to 363 ms. Tries again after 2, 10 and 30 s, then `ABSENT` (`picks at random` is the line's word: no pick was due) |
  | (2) | `library.idx`'s first sector, the same | No restart. Its 4 reads a boot all in setup, 14-20 s before the Play, so no look under the track: no cut, 0 underruns, passes of up to 23 ms. The session's build, 10.6 s |
  | (3) | A cover's own sector | `a read failed: the placeholder`. No restart |
  | (3) | `/.player/thumbs`'s directory | Covers decoded and shown, 1.3 s each against 0.19 s: 3 looks, the card copy unwritten. 0 underruns |
  | (3) | The waveform file's first sector | Two reads a track, `no shape for this track until it changes`, plain lines |
  | (3) | A listing | `the walk FAILED (a listing ...)`, again at 60 s, twice at most; the library as saved; that folder's tracks can't open |
  | (3) | A Pending file | The library updated, that file by its path. Read once more at the next boot, and twice in the session a walk adds it: the update step's compaction starts the scan's rest again |
  | (3) | `tags.bin`'s head | `D unread`, `library.idx` loaded, no card jobs; both the same by CRC |
  | (3) | `tags.bin`'s middle, no walk to merge | `the walk FAILED (reading tags.bin)`, again at 60 s; both the same by CRC |
  | (3) | `tags.jnl` | `taken as far as they read`; the compaction and the update step go on, and it heals |
  | (3) | T's one sector, a new file | `the update step ...: FAILED: the last library.idx loaded again, as it was`; the same by CRC |
  | (3) | A new T (a root of generation 4), its one sector | `its T ... unread`, the old library, no card jobs |
  | (3) | FSINFO for good: no R1; an R1 error | A normal boot but for the free count (`unknown (@count)`, `free=?`) and, no R1, setup 5.4 s (two failed reads, one the switch's own look); not another card |
  | (3) | FSINFO's read at the mount alone, DO low 3, 5, 12 s | Setup 8.2, 9.7, 17.7 s (4.7-4.8 s healthy); the identity read, with 0 sectors; a normal idle session but for `size=-`. (At every read of it, 2.2-3 s: R R held, but the switch's own look at the root runs inside that hold, and the firmware makes no such call) |
  | (3) | `tags.bin`'s middle, once, under a compaction | `compaction FAILED`, no restart, the next boot merges |
  | (5) | Silent 3 s under a compaction, a walk to merge | The breaker finds 0, 1, 2: R R, a held boot, its note; a restart from it, the same again: RR.RR. |
  | (5) | One restart counted, then a panic; a reset by RTS (a flash's, and a power-on's reason); another card, its identity read; 31 minutes of a session | Each time 0 found at the next boot |
  | (5) | One restart counted, DO low 6 s: the identity unread | Counted: 2 found, a held boot, `no restart (this boot holds the card jobs)` |
  | (7) | `gb`, T's one sector | Fence up 16.7 s, FAILED, `library.idx` back, the queue 3 of 3 at its place, Auto DJ rejoined in 1.5 s. PSRAM's lowest 889,360 B in the fence, 72,284 B in the rejoin after it; nothing failed |
  | (7) | T's one sector, `library.idx` saved with a Pending track | One FAILED at the scan's end and no second fence in 7 minutes, that track played 3 times, under 0.1 s each (512 B, `Unreadable` once read). `gb` then asked one: nothing playing, a second FAILED, fence up 16.4 s, `library.idx` back, Auto DJ rejoined in 1.5 s; short tracks playing, no fence in 4.5 minutes. Not reached: two at the scan's end, `2 update steps failed` (that file not read again, so no new records) |
  | (8) | `/music`'s listing, `/.player/thumbs`'s directory, drags on a list | 9 looks, none under a scroll. One with a drag just asked: a pass of 408 ms, the loop waiting for the bus, the finger down after it; that drag and the next 23 fps. Six around a run of drags: two drags' `down` took 619 and 624 ms, the press's draw waiting for the bus over two looks each, the scripted finger's whole 580 ms over by then, so each read as a tap, no scroll: the first opened an album, the second a track's bar on it, nothing played; the next drag 23 fps. Two with no drag: dark; as a shot's rows went out, a pass of 368 ms. The panel read back after, each time: clean |
  | (9) | `/.player`'s directory, one write's sends | `kept`, no remount, `queue.txt` new from that save, no failure |
  | (9) | The same, for good, a track playing | `couldn't replace`; the second failed write of each of the first two saves a remount, each remount a cut (at about 3.4 s and 10.3 s of track); after two, `[card] writes kept failing`; then the saves fail softly after waits of 20, 40, 80 s, saying 40, 80, 160 s; 0 underruns |
  | (9) | The same, a walk to merge, at what by its time is the compaction's first open | R R, a held boot. Nothing lost |
  | (9) | A FAT sector, one write's, in a queue's save (the old file's and the next free cluster's: one sector here, so both times the new file's chain in the save's close) | `couldn't replace`, `queue.txt` as it was, saved 10 s on. A cluster lost, below |
  | (10) | Silent 3 s at the waveform file's first sector, lit | R R first, the reads meeting the boot's walk. Then, in the held boot: 4 remounts in 12.8 s and no cut: nothing was playing, and a Prev's two tracks failed to open; `gc`'s reads not asked 4, 6, 20, 41 ... 422, no driver lines; one real read 301 s after the last failure. A write over the sector: 4 more. The switch's silence of 3 s, no contact moved: 4 more, the count of silences from 0 |
  | (10) | No token there | 42 faults: remounts 0, stopped 0. Two reads a track that lasts, at most one a short track, 1.5 s each: 786 underruns in 21 breaks by track 30 of 32, the two long ones 53 in 2 and 81 in 2 |
  | (10) | Silent 3 s, every slot of the Auto DJ index | After the boot's walk, dark at the Play: remounts, and the one that met the job the last began restarts: R R. In the held boot, paused 5 s in, 9 remounts in 60 s, no read reaching the card for 4:44, then a skip and the last 3: `[card] the card kept going silent`, `[wave] ...`, `[dj] ...`, picks with no row, no restart |
  | (10) | DO low 3 s after a read, the same band | After the boot's walk: 12 remounts, `the card jobs COULDN'T begin again`, too silent, no restart |
  | (10) | Silent 3 s at a write, 4 clusters from the next free, edits | Saves fail, each a cut, waits of 10, 20, 40 s; `[card] writes kept failing` at the 4th; that remount met a job: R R, held, in 2.5 minutes |
  | (11) | Every slot, no token, joined | Picks go on, all at random, 1.5 s a pick (its first read; a second fails at once on the FIL's error), 998 underruns in 25 breaks; a row's two failures running, `DAMAGED (the read failed twice ...)`; no remount |
  | (11) | One row's sector, silent 3 s | 4 remounts, 2 stopped reads, `DAMAGED`; a new session from that track doesn't read it |
  | (11) | DJRF's first sector | `the join: a read ... failed`, again at +10, +10, then `3 times`; `De` plays nothing; with the fault off `Dc` joins and `De` plays |
  | (11) | DJPH's middle entry, Auto DJ off | The button twice: 2 looks, `Found no track with Auto DJ neighbours: try again` at the first, no toast at the second, then Shuffle all in its place |
  | (12) | CMD9 at a re-init only | `Card Failed! cmd: 0x09`, the init 352 ms, `kept` counted, no restart |
  | (13) | The first card read inside a compaction's `FolderCursor::begin()`, a walk to merge | 13 boots (4 of them lit): no restart, `kept` 2 a boot, `compaction FAILED`; the files the same by CRC over the 9 dark ones. PR 35: a restart at 3 of 9 |
  | (13) | `tags.bin`'s middle, a walk to merge | `@count` the same over 3 boots, none lost; no token, over one boot, the same. PR 35: 3 clusters a boot |
  | (13) | `/.player`'s directory, a long track | No cut, 0 underruns in 180 s of track; tries at +10, +20, +40, +80 s and the next said for 160 s, passes of 327 ms. PR 35: a cut at each try, every 10 s |
  | (13) | The same, no token | One read a try, 1.5 s, not 3: 13 underruns in 180 s of track, at those waits. PR 35: 721 in 81 s |
  | (4) | Every command silent 20-30 s, 8 s for the flipped byte (the switch: no contact moved) | Under a walk, stopped, nothing asking till its retry: `the walk FAILED`, one restart at the retry, the next boot's walk `1 added` (a file the switch made before the walk and the silence); a status first: `its records opened again`, no restart. No `kept` line in any. Playing: cut, the remount at the first read after. `@count`: `@err 4 count card` while out and after, until a read made the remount. Out 50 s: the console answers, no hang. Auto DJ: `the maps and the session kept`. A flipped byte of sector 0: `ANOTHER CARD`, restart |

  **Real pulls** (the same day, by hand, no switch: the clean firmware of this tree, e27515b, the spare, and a second card, 16 GB, FAT32, its brand not noted. The console asked for the walks, `gw` again 2 s after each end, but in the row for the walk's own retry.) No `kept` line in any, no crash, every restart accounted for:

  | Item | Pulled | On the device |
  |---|---|---|
  | (4) | Under those walks, 2 min 40 s out, an mp3 added on a PC | `the walk FAILED`, 50 times; at the first `gw` to find the card back, one restart, `Card back: restarting`; the next boot's walk `1 added`, `Found 1 new track`. The update step took its tags two boots on: the walks left the scan's end no room |
  | (4) | One walk, about 30 s out, nothing asking till its retry | `the walk FAILED (a listing ...) (walked again in 60 s)`; 60 s on `the walk again (retry 1 of 2)`, `the card answered again ... with a card job under way`, one restart |
  | (5) | Under those walks, 25 s, the restart before it counted | One restart, the second in a row. A held boot, its note on the screen, no card jobs |
  | (5) | Under them, a restart; a real power cycle (USB out, the power button held till dark, USB in); under them again, a restart | The boot after the second pull not held: the power cycle cleared the count |
  | (4) | A track playing, 2:38 into 4:00, silent mode, about 20 s | The track cut, 137 underruns in 1 break. The next track's read and Auto DJ's pick fail, another pick cued and paused, the toast `the next track is ready, press play`, 9 s after the pull; two healthy rows `DAMAGED`. The queue's save fails; its try 10 s on makes the remount: `its records opened again`, no restart. The place in the track gone |
  | (4) | A track playing over Bluetooth, 1 s from its end, 18-37 s | The next track's first read ends it, 66 underruns in 1 break; the same pick, cued and paused. Saves fail, waits of 10 and 20 s; the third try makes the remount, no restart. Play from the console works, from the pick's start |
  | (4) | About a minute, under a `@count`, the panel woken and two tabs tapped | No hang: the console and the panel answer. `@status`: `card=fat32`, its size and free as held, throughout. `@count`: `@err 4 count card` 11 times of 11, at least the last 3 after the put-back, until a Play from the console: the next track's open made the remount, 1.6 s after the key; then whole |
  | (4) | Under a scan (Rescan), 18-46 s, 14 journal chunks waiting | `compaction FAILED` at its first open, `the update step ...: FAILED before its fence`; 28 s on, nothing asked, by the timing the refused chunk's retry: `its records opened again`, no restart. The scan went on and merged them, and the Rescan ended in its update step |
  | (4) | A track playing over Bluetooth, 7 s: the spare out, the second card in | `ANOTHER CARD`, `Another card: restarting`; up on it, 0 tracks, with a `/.player` written as on any card |
  | (4) | The second card, under its free count, the same card back | `@err 4 count card` until a walk's read: `the same card`, a job under way, the board restarted: `Card back: restarting` |
  | (4) | The second card out, the spare back | `ANOTHER CARD` at the next read; up with 19,413 tracks, the queue at the entry its file had, the place in the track gone, the Rescan's journal kept |

  A walk under a Bluetooth play on 7.5 KB, and a scan, are in the stacks below. Beside the rows: a touch during a pull seeks, as any touch (a tap on the bar; it put the next play 2:08 in). A lit panel's worst under the walks' failures: `awake in 775 ms`, a pass of 583 ms. One `A2DP down (signal lost)` 164 ms after a pull's first error, back by itself in 14 s, the only one, no cause in the log. And `the card doesn't answer (/music, or its records: the card pulled?)` on the second card, answering, 10 s before any pull there: it has no `/music`; the words are wrong and nothing else is.

  **(6) The stacks,** least left, `gs`, the driver's log lines on them. The worker:

  | The path | On 6 KB | On 7.5 KB |
  |---|---|---|
  | A whole compaction and update step, no fault | 2,044 B | 3,592-3,612 B |
  | The first read in the cursor's begin | 1,512-1,660 B | |
  | `tags.bin`'s middle | 1,576-1,848 B; no token 2,076 B | |
  | `/.player`'s directory at the compaction's first open (`hidx.tmp`) | 1,604-1,904 B; DO low 1,500-1,636 B | |
  | The next free cluster's FAT sector under the compaction's writes | 1,844-1,852 B | |
  | The first card read inside the reopen of D (`beginMerge`, the cache cleared by the switch) | 1,112-1,116 B | 2,640-2,652 B |
  | The same, DO low 1.5 s: the identity's lines inside the look | 720-912 B | 2,288-2,524 B |

  Under 6.3.1's 1 KB, so the stack grew, 6 KB to 7.5 KB. That read needs a sector that fails there and not at the `hidx.tmp` before it, and a cache miss. Internal RAM's lowest while a step ran on it, nothing playing: 55,696-55,952 B with the headphones linked, 70,092-70,168 B with no link (the 1.5 KB asked). A whole walk under a Bluetooth play on it: 45,468 B, `min=44K`, `ram=52K` with the worker gone, 0 underruns, passes of up to 27 ms, no failure. Then the Rescan's scan under the next Bluetooth play, 52 s: `ram=48K`, `min=43K`, the day's lowest, no new underruns, no `gs` in it. OPUS.md's G5 holds, steady 50 KB with no step and 42 KB the session's lowest. 6.3.1 asks of a scan the 50 KB the soaks kept: under it while a step runs, as 6 KB would have been, 1.5 KB higher (on 6 KB a step under a play on the speaker reached 45,396 B). Not a soak, and no failure. The decoder, of 16 KB: 13,160 B on the 320 kbps MP3, a fault in its file no deeper; 13,108 B the lowest on any MP3; under an open that fails, 11,752 B with the look, 12,260-12,556 B with a silence or DO low; 5,356 B on Opus. The loop, of 8 KB: the look on its own read left 3,444-4,204 B, with DO low and its remounts 3,248 B; a boot's lowest with no fault 3,480-3,788 B; 2,548 B the lowest of all, a held boot under DO low at every read of FSINFO.

  **Found:**
  - **A silence under a compaction still loses clusters.** Each guard restart in its first pass, at `tags.bin`'s middle, silent 3 s: 3 clusters, 48 KB, `hidx.tmp`'s as in 3.2.2, 96 KB a held cycle, only a disk check gets them back. The look's cases (no R1, once, no token) lose none. A restart under the walk or at the compaction's opening: none.
  - **A failed write of a FAT sector in a queue's save** loses a cluster, 16 KB: the file is whole, as the table says.
  - **A kept read under the decoder ends the track.** The look finds the card fine, and that read's error is the file's end: 3:53 of a 4:00 track gone, the next one plays, no word. As before the look, where it was a cut. Since then (2026-11-05) the second try (above) reads it again in that call: such a one-off plays on, for every reader, and a lasting one ends the track a round later, as below. MEASURED since (the second try on the device, below).
  - **A pull runs the queue out,** about 2 s an entry as each open fails, to the end, paused; the put-back then saves that as the place. Older than this work; `cardBack()` only saves it sooner. **Since**: the card hold, above, MEASURED with the switch (the card hold on the device, below).
  - **The guard's restart doesn't wait for the queue's flush:** the card silent again, the save fails and 1.2 s later the edits since the last save are gone (`saved now ...: FAILED`, then the old queue at the next boot). The line said "the queue saved" before the flush; it no longer does. **Since**: the restart's wait for the queue's flush, above, MEASURED with the switch (below).
  - **`@status`** says `card=fat32` until a FatFs call finds the card out, then `card=none`; `size=-` after a size read that failed, until an init answers it: a CMD9 unanswered at an init, or none sent, the select timing out under DO low at the mount; and `card=none size=- cid=-` for a held session whose first commands met DO low, the card answering.
  - **A silent or DO low fault meets jobs more often than (10) said:** a remount begins the jobs again, the walk under the next one restarts. So the rig's "about 4 cuts" and "12 cuts" came here as 4 and 12 remounts, in a held boot or dark after the walk, R R first in the others, few of them over sound: the player paused itself after the first ones, so the rig's seconds of sound aren't measured. The bound held each time.
  - **The card's ledger:** 546 clusters fewer at the end: 279 cover copies (lit sessions over many albums), 236 from the check's own restart under a compaction, 27 from nine of those guard restarts, 2 from those saves, 2 not placed. The `/.player` files back by CRC at the clean-up, but for the Opus open cache and `device.txt`.

  **With the second try** (2026-11-05, after this check: ESTIMATED from its own figures and `lib/SD`'s code, and the rig's table above is from before it too; the rows the second try's own check ran, below, are MEASURED). A read the look keeps is read once more in its disk call. A one-off reads then, whoever asked, and the rows' failure is gone where the switch failed the read once. A sector that keeps getting no answer pays a second round at each read, the driver's 3 × 100 ms (three `no token received` lines, then `Card Failed!`) and a second look (53-67 ms): about 710-730 ms under the volume's lock where it was 355-365 ms. The SPI bus is held through each round and free for a moment between. The ring holds 65,536 frames, 1.49 s, and the decoder refills it when two 1,024-frame passes won't fit, so steady play has about 1.44 s in it: one such hold leaves about 0.7 s, where it left 1.1 s, and FatFs lets the lock go at the end of each call. So:
  - (2) The Auto DJ index's first sector: passes of up to about 730 ms, not 363; 0 underruns still the projection; `kept` 2 a try. `library.idx`'s first: about 1.4 s more setup, still before the Play.
  - (3) A cover's own sector: the placeholder a round later. `/.player/thumbs`'s directory: about 2.4 s a cover, not 1.3 (6 looks, not 3), on the worker; 0 underruns projected. The waveform file's first sector: its two reads a track about 730 ms each. The listing, the Pending file, `tags.bin`, `tags.jnl` and T: the same outcomes, each failing read a round longer.
  - (8) The pass of 408 ms about 770 ms; the drags' downs of 619 and 624 ms, over two looks each, about 1.2-1.4 s over four, still a tap.
  - (11) DJRF's first sector: each try of the join a round longer. DJPH's middle entry: 4 looks, not 2, the button's answer a round later.
  - (12) CMD9 at a re-init only: if the read's fault lasts, two inits of 352 ms, about 1.3 s in all.
  - (13) The first read inside `FolderCursor::begin()`: if the switch failed that read alone, the second try reads it and the compaction goes on; if it lasts, `kept` 4 a boot and the same `compaction FAILED`. `/.player`'s directory under a long track: passes of about 690 ms, not 327; 0 underruns projected; the save's waits as they were.
  - The decoder's own read of a lasting sector (the Found item's): the track ends about 730 ms after that read began, not 365 ms, and the ring then holds about 0.7 s for the next track's open.
  - The same as before: every no-token row (one try, 1.5 s: (10)'s 786 underruns, (11)'s 998, (13)'s 13), every row whose look found the card silent, DO low past the look's end included (no second try), the breaker's rows, and the writes ((9)). A DO low that ends inside the look ((6)'s 1.5 s) can now be kept and read again; that read is no deeper than the look before it.
  The risk the projection can't rule out is a hold soon after a track starts, while the ring is still filling (flat out to 500 ms, then 1.5x): one there that left no underrun at 365 ms may leave one at 730.

  **The second try on the device** (2026-11-05: the same Core2 and spare card, this work rebased on main's
  e532239, with 3.8's switch: no R1, reads only; the bench's 4:00 MP3 at 320 kbit/s; silent test mode). MEASURED:

  | Failing | On the device |
  |---|---|
  | The playing track's sector at 10 % (24 s in), once | `1 of them reads that worked when asked once more`; the track played on, 0 underruns, 0 breaks; `gc`'s `1 reads asked once more read`; a pass of 369 ms. Before, the track ended there (Found, above) |
  | The same, for good | `kept` 2 for the one read, 0 healed; held about 750 ms; the track ended, and the next joined with 669 ms of it left in the ring; 0 underruns |
  | The track's sector at 1 %, about 1.2 s after its start, the ring at 580 ms, once | Healed, the track played on, 0 underruns, a pass of 369 ms |
  | The same, for good | The track ended 1.9 s in; the next joined with 196 ms left in the ring; 0 underruns. The projection's risk, close but no underrun |
  | (2) The Auto DJ index's first sector, for good from the boot, a track playing | Tries at the boot, then 2.7, 10.7 and 30.8 s on, each `kept` 2, then `ABSENT`; no restart, no cut, 0 underruns; passes of up to 702 ms (363 before) |
  | (13) `/.player`'s directory, for good, the bench's track, an edit | The save's tries 2.7 s after the edit, then 10, 20, 40 and 80 s on, the next said for 160 s, each `kept` 2; no cut, 0 underruns in 180 s of track; passes of up to 713 ms (327 before) |

  The loop task's stack: 3,548 B its least through these, in the (13) row, against `loopstack::kMinLeft`'s 1,536 B.

  **The card hold and the restart's wait on the device** (2026-11-05: the same Core2 and spare card, this work merged
  with main's 043d16e, with 3.8's switch: `S` makes every command silent for its time, a pull with no contact moved,
  and one real pull by hand; silent test mode). MEASURED:

  | Failing | On the device |
  |---|---|
  | A pull of 25 s, the bench's MP3 8 s in | That track cut where its read failed (193 underruns, 1 break), as before; `the card is out: 2 of 11 holds there, not skipped`, the screen woken; tries 2, 8 and 18 s on, the third 0.3 s after the silence's end: `the card answered: 2 of 11 plays on`; `queue.txt`'s place that entry. The loop's longest pass 1.8 s, the panel waiting on the bus |
  | A real pull by hand, the bench's MP3 16 s in, the card out about 24 s | As the switch's: that track cut (109 underruns, 1 break); `the card is out: 2 of 15 holds there, not skipped`, `Still no card: is it all the way in?` with the screen woken; tries 2, 8 and 18 s on, the card back by the third: `the card answered again (the same card)`, `the card answered: 2 of 15 plays on`. The loop's longest pass 1.76 s. A restart then: `restored 15 of 15 ... at 2 of 15` |
  | A real pull under a Bluetooth play, the card out 24-42 s | The link stayed up: each try started the stream about 0.3 s after playback asked, and it suspended between tries (the link to sniff); at the put-back `the card answered: 3 of 15 plays on`, the stream started 0.53 s later, in the headphones. The pull's cut held a lit screen 3.6 s (the playing track's failing reads, before the hold began); each try after it 1.2-1.9 s |
  | Another card (16 GB) put in during a hold | `ANOTHER CARD in the slot`, `Another card: restarting`. **Found:** in the 0.7 s before that restart, every entry after the held one failed on that card and was skipped (`can't play it`, ten toasts): the hold asked only whether a mount found a card, any card. The place stayed: the queue's loop, which writes its position, is held from that line on; the spare back, `at 5 of 15`. **Fixed since** (the hold asks `mountCardOut()`): the same swap by hand, the try that met the 16 GB card failed and held, no skip, `Another card: restarting`, the 16 GB card's boot; the spare back, found by the next read, `at 5 of 15` |
  | A real pull under the boot's walk, put back before the walk's retry, no edit waiting | The walk's retry found the card: `with a card job under way: restarting`; the flush `the file was up to date`, the restart 1.2 s on, as before; the queue at its entry |
  | A pull of 150 s | Seven tries, at 2, 8, 18, 36, 68, 99 and 120 s (each failing open about 1.9 s), then `the card still out after 120 s: paused at 2 of 11`; Play after the put-back played that entry |
  | A resume point (paused at 0:20, a restart), a pull of 30 s, Play | Held, 0:20 kept; a pause during a try kept `start point waiting: 0:20 (anchored)`; Play after the put-back played from 0:21, no Skipped |
  | A pause before the pull, no restart between | Play resumed from the ring at once (the file still open); the pull then cut that track, and the hold took the next entry |
  | The next track's first sector, an R1 error for good, the card in | `Skipped Bench FLAC: no audio in it`, the screen woken, the queue on: no hold |
  | A pull of 58 s under the boot's walk, an edit; the card silent 5 s at the guard's flush's first data write | The walk's retry found the card back: `with a card job under way: restarting`; that flush `FAILED`, then `the queue not saved: the restart waits for a flush that works, the next in 10 s, at most 30 s`; 10 s on, `the queue saved 10 s after the card came back (flush 2): restarting`; the next boot had the edit, 15 of 15 |
  | The same, the card silent 40 s at that write | Flushes at 0, 11 and 31 s, each `FAILED`; `restarting with the queue unsaved after 3 flushes in 32 s: queue.txt keeps the last one saved`; the next boot that queue. The breaker's second counted restart: `the guard restarted 2 times in a row: no card jobs this boot`, as before |

  A 3 s pull under the walk doesn't reach the wait: the walk fails at its first listing and stops, so no job is under way
  when a save finds the card back.

  **What the switch can't show** (the real pulls answer only for a card gone by hand, then back or swapped: none met a write on the wire, none outlived a restart): the card never saw the command, answers everything else at once (but for a 500 ms select at 3 boots' first init right after a restart), and a silence ends by a clock and doesn't outlive a restart. So "no restart" is for such a card, and R R then a held boot its best case. A write fault never reached flash. A shot reads the panel back between frames, and no frame is drawn during a look.

  **Not run on a device:** the restart's wait for a flush that fails, with a real pull by hand (the switch's silences stood in); the second try's other rows ((3)'s covers and their directory, (8)'s drags, (11), (12), (13)'s cursor), whose costs stay the ESTIMATED ones above; real pulls under a build, a compaction's writes or any write in flight, or a second brand for certain; a file added on a PC on a pull under a scan; a card out past 2 min 41 s, or a boot with it out; a cover as the read that remounts; a fault other than a pull under a Bluetooth play; a soak of a step under one; a T with records, or a body beyond T's one sector; a real failing card; a look under a list actually scrolling; (7)'s second FAILED at a scan's end and its third-fence line, Rescan's words and the page's Can't read on screen; two long presses; a no-token switch on one slot's sector; all but sector 0, the boot sector and FSINFO; DO low until CMD0 (the switch's ends by a clock); FSINFO's R1 errors for 1-3 s at the mount; a FAT sector of the old `queue.txt` alone, for good, the first save on a card with no `queue.txt`, a fresh card's first free cluster; a window sector for 2-12 s; FSINFO's read at a re-seat, the second FAT, a band under a foreign held boot (such a boot itself ran), 9 or more Pending files, and a sector that reads and then leaves the card silent, each time (the switch has no such kind).
- **The card worker** (`app/CardWorker`): Thumbs' worker, generalised: a
  task on core 1, made for the first step and gone 3 s after the last, a
  7.5 KB internal stack, handed one step at a time by the loop (a function
  and its context) at the priority ScanScheduler says, raised or lowered
  while it runs (a cover drops to 0 when a list starts moving). A cover is
  one of its steps: Thumbs keeps its job and its PSRAM buffers, and no
  longer has a task of its own. `gs` prints its stack's least left over
  every life of the task (each life's own high-water mark starts again)
  and internal RAM's lowest while a step ran (sampled as each step starts
  and ends and at each loop pass during it), since the boot or `gs0`
  (2026-10-08 review: the last life's mark and the lowest since the boot,
  neither what L3 and L4 measure).
- **The loop's side** (`app/CardTasks`, every pass after the UI's): the
  finished step taken in (`stepDone()` with its time and, since
  2026-10-09, its units), the boot's walk 2 s after the UI's first frame
  (`armWalk()`), the scan only once that walk ended (D's to-do is known
  then: 3.3.9), the work flags read only while the worker is free (a step
  may change them), the scheduler's `update()` with N7's inputs (and
  `dark`: the UI isn't up and lit), then the step: `CardJobs::prepare()`
  on the loop (its memory, the scan's file, the slice: 18 ms lit, 60 ms
  dark), `step()` on the worker, `finish()` on the loop after it; while a
  step runs, its priority each pass and, when the scheduler says
  `Out::cut`, `CardJobs::cutSlice()` (3.3.9). Between steps, a chunk
  waiting 5 s with the worker free is written from the loop (the floor, a
  pause); one the
  card refused is offered again 30 s later (`CardJobs::idleFlush()`,
  `Config::retryMs`), not every pass (2026-10-08 review: every pass, each
  a FatFs open, about 1 s of the SD driver's retries on a pulled card and
  a write attempt on a full one); and the scan's memory goes back after
  10 s without a scan step.
- **The scheduler's inputs** (3.3.9's notes): `listMoving` the page's
  `animating()` (none while the screen is dark or a modal is up:
  2026-10-14, below);
  `input` what `stepIdle()` takes (a touch, the console, a key); the
  ring's `bufferedMsNow()` and a new `ringCapacityMs()` (1,486
  ms: 65,536 frames); `underrunsNow()`; `decodePassUs` a new peak the
  decode task raises after each pass and the loop takes back to 0
  (`takePassPeakUs()`); `decoderAtEnd` the heard track's source ended
  (`GaplessJoin::frozenLength()`), while playing only (a track paused or
  stopped at its end would otherwise hold the scan for good); `trackSeq`
  the backend's; `seeking` a start not taken up yet (`positionKnown()`
  false: a seek's, a skip's) and `seekSeq` a new `PlaybackController::
  seeks()` (the seeks that did something); `btSetup` a pairing or the
  link Paging, `btSeq` the link's ups and downs (`btLinked` and
  `btControlUp`, the link and its AVRCP, and `btLinkSetup` and
  `btLinkSetupSeq`, the radio link being set up before it, since
  2026-11-19); `usb` external power; `battery` the reading as it came, -1
  until the first (the UI's snapshot keeps its clamped copy).
- **The walk** (`CardJobs`): its first step writes the scan's chunk (N7's
  rule, and `append()` refuses during a walk), opens T (streamed on the
  first walk after a commit, through HIDX after), D (`KnownD`) and
  `walk.jnl` (`WalkSink`), then lists; each step is a slice of CardWalk's
  steps (3.3.9; until 2026-10-09 one CardWalk step, a third of a folder).
  **T that fails as it streams** (CardWalk's `Error::Transfer`)
  makes the walk start over without T, against no identity (D then
  records a walk against none: the next boot's walk is a first one and
  tries T again); T that won't even open is left out the same way. A walk
  asked while one runs runs again after it; a walk asked while D still
  has one to merge waits for that compaction, and a merge that fails
  isn't handed again until something asks for a compaction (the update
  step, `gr`, the next boot): on a full or pulled card the boot's walk and
  the scan then wait for the next boot (2026-10-08 review: it was handed
  every pass, each step a `LibraryWrite` that held the idle power-off
  off). A walk under way goes on to its end when the update step is
  asked: the compaction before the build can't run while it writes
  `walk.jnl`.
- **A walk that fails** (2026-10-09; a `walk.jnl` write the card refused
  on 2026-10-08, CardWalk's `Error::Sink`): the log names the error
  (`[card] the walk FAILED (the journal's write) after N steps: nothing of
  it counts (walked again in 60 s)`), and `CardTasks` asks it again 60 s
  later, twice at most a boot (`kWalkRetries`; a walk that ends
  meanwhile, `gw` or `g0`, disarms the retry: the 2026-10-09 review, a
  second whole walk a minute later). The scan goes on (the loop's
  sources; D's rest as it was). Until a walk lists the card into its
  records (`LibraryUpdate::walkListsCard()`: T in use, a walk to merge, or
  D walked), no update step is asked after a failed walk (`[card] the
  update step (the scan's end) waits: the walk failed, and the card's
  records don't list it yet`), and the failure's line ends `; no update
  step until a walk lists the card`; a fresh card's included, whose
  records are none at the failure (a build then would walk /music:
  `recordsListCard()`, true until the scan's first chunk; the review: the
  line left the words out there, the very case they are for). The update
  step itself refuses while `recordsListCard()` is false (3.9): on N11's
  card the first boot's walk failed, the scan read the 204 files the loop
  named, and the update step at its end built the library from them,
  19,410 tracks to 204, saved for the next boot. The walk that lists the
  card changes D, so the scan's end asks again.
- **The walk's news is the files new to the index**, not to D: an index
  built from T, or walked from /music, lists files D has no row for yet,
  so the walk's sink counts its Added rows the index can't find
  (`Config::indexed`, `findTrack()` read on the worker: nothing changes
  the index while a step runs). That count is the toast ("Found 12 new
  tracks") and U11's (`buildAfterWalk()`); with none, the update step
  waits for the scan's end. The first boot on a card with no records thus
  walks /music into a path-named index (every track Pending), the
  background walk finds every file new to D but none new to the index,
  the scan reads them all (the playing track's, the queue's and the
  Library tab's first), and one update step shows their tags: no pause in
  between.
- **The scan.** Its "rest" is D's merged view (a `TagStore::View`) kept
  open across steps: each unit looks at most 512 rows (the host tests
  use 3) for the next Pending one, and a step takes files until its slice
  is up (3.3.9), 32 at most. It is closed before a walk or a
  compaction (they write what it reads) and opened again after, the chunk
  written first so the new View has what the scan read. A file a loop
  source named (the playing track, the queue's next 3 and 200, the
  Library tab's album, artist or folder, looked at in its first 512 rows)
  is taken at `f_stat`'s size and time; a rest row at the walk's (D's),
  and skipped when the file's size isn't that any more (changed since:
  the next walk sees it). An open View hasn't seen files the loop's
  sources read meanwhile: a read set of their path hashes (4,096 slots,
  half used at most; past that a file may be read twice, never missed)
  keeps the View from reading them again, cleared when a View opens. A
  file read is recorded Scanned (Ok or Partial) or Unreadable; a read
  that failed isn't recorded (read again at the next boot); a gone,
  changed or not-audio file is skipped. The chunk goes to `tags.jnl` at
  100 files, at half its 32 KB of entries, 5 s after its first record,
  at the View's end, and before any other job; a journal full to its 32
  chunks refuses it, kept, until the compaction the store then asks for.
- **What the loop learns from a scan step**, for each file it took (a
  slice's several, `CardJobs::file()`): the index's track for the
  file stops being Pending (`LibraryIndex::clearPending()`, a new
  portable call that changes nothing else), so the playing track, the
  queue and the Library tab's page don't name it again; the playing
  track's record goes to `Library::setOverlay()` (N9's overlay, owned by
  Library in PSRAM, through `LibraryBuilder::viewOf()`), and Now Playing
  shows its tags at once.
- **The scan's end** (nothing for any source, no walk asked or running):
  the update step, when records reached `tags.jnl` since the last update
  step (`CardJobs::newRecords()`, a chunk the journal may still take
  included), the walk changed D, a Rescan was asked, or the boot loaded an
  index the scan had gone past (`Library::softStale()`: D's CRC or the
  journal's sequence differ from the saved soft inputs). A read whose
  chunk the card refused (full) isn't news: the build would find the track
  Pending again and the scan read it again (2026-10-08 review: an update
  step every few seconds, each holding the loop, on a full card). Not when
  the rest stopped on a read error (`Done::restFailed`: the card pulled): its
  rest is asked again a minute on, twice at most (`restRetries_`), and else the
  next boot's scan's end has it. Nor after two update steps in a row that failed
  on a read and loaded `library.idx` again (`reloads_`): its Pending flags come
  back with it, the scan reads those tracks again, and that moves the journal:
  a compaction and a fence each time round, for as long as the sector stays
  bad (a Rescan, a walk's changes, `gb` and g0 still ask, once each). After an update step, built, failed
  or deferred, what the journal had asks for no other: only new records
  (or a walk's changes, a Rescan) do.
- **The update step at N10** (3.4.2; N12 moved its build and its save to
  the card worker behind a fence: 3.9): asked (the scan's end, U11, `gb`,
  g0's walk); the scan and the walk hold (`updateWanted`) while the
  journals are compacted (a worker step, the chunk with it); then, with
  the worker free and the safe point reached (not playing, or 20 s left at
  least and no seek in the last 2 s; since 2026-10-09 the last pause and
  5 s, 20-30 s: 3.4.2), the status line says "Updating
  library…" (0.6 s, so it is drawn before the loop stops), and
  `runUpdateStep()` checks the memory
  (`Library::roomToBuild()`: free PSRAM with the index's and the queue's
  bytes at least 1.1 x the index's size plus an eighth plus 96 KB, and
  the new track table, the builder's reservation from the headers' counts
  (`LibraryBuilder::trackSlots()`), fitting the old table's block, which
  the index keeps across the rebuild (`LibraryIndex::keepTrackBlock()`:
  the build or the load takes it again when the table fits, else frees it
  first), or the largest free block with a sixteenth to spare (ESP-IDF's
  TLSF rounds a request up to its next size class, a thirty-second,
  before it searches, so a free block of the table's own size isn't found
  for it); ESTIMATED, L4 measures), else writes the build-at-boot marker
  and toasts "Library updates at next boot". (2026-10-08 review: the
  check was "the largest block or the old track table", whose second
  half could never pass, the old table being exactly the new one's size
  before the margin; at 20k it deferred every update whose largest free
  block was under about 680 KB.) `gb!` asks the step with the check made
  to fail (L4.4). Then `rebuildLibrary()`: N3's remap through
  `queue.txt` around `Library::rebuild()`, **on the loop**, which is held
  for the build (about 9-14 s at 20k, ESTIMATED; under 0.1 s at 77
  tracks), as `g0` held it before; "Library updated" after. A card that
  doesn't answer (`/music`, or the records the boot opened: pulled while
  on) fails `rebuild()` before it touches the index, and the queue reads
  back the same ids (2026-10-08 review: the step walked the absent
  `/music` into an empty library and stopped the player). The build on
  the worker behind the "Updating library" fence, the queue's remap split
  around it, the save on the worker and Thumbs' pools freed are N12's.
- **`LibraryWrite`** holds while a compaction runs and while the update
  step is under way; the idle power-off's shutdown and the CPU speed's
  restart write the scan's chunk next to the queue (`flushNow()`: the
  worker's step finished first).
- **The status line** (3.3.6): on a Library page (the card's library, not
  a synthetic one) while there is something to say, a Small line across
  the list's width at y 220-239 (`uitext::kStatusW`), the list's band
  shortened by 20 px under it; drawn when its text changes, at most twice
  a second, never while the list moves (the band isn't changed under a
  fling either), again after a sheet or the dark. "Checking the card…"
  from the walk's arming to its end, "Reading tags N / M" while the scan
  has work (M: the files new to the index, the changed ones and the
  index's Pending ones, a walked index's being all of them, raised to N if
  passed), "Updating library…", "The last transfer
  didn't finish" when a plan is on the card and nothing else is said.
  The toasts are `Ui::note()`s. The Output tab's Library row and its
  Rescan tags button (3.3.6) aren't built (the console's `gr` is).
- **Covers** (2.14.3): an album with the transfer's thumbnail
  (`kTransferThumb`) reads `/.mstream/thumbs/<h>/<8 HEX>.565` first,
  keyed by its album folder's path hash (`thumbfile::pathHash()` of
  `/music/Artist/Album`, 2.3.3's), its header checked (MPTH v1, the hash;
  a "no picture" file is the device's marker, never the software's: a
  miss), never written; a miss falls to the folder's image as before.
  `hasCover()` is true for such an album with no image at all. The folder
  image is **streamed**: its header walked at offsets
  (`jpeg::parseFile()`, a new portable call: a few reads of at most 64
  bytes, segments skipped by their lengths, so EXIF past 64 KB costs
  nothing), TJpgDec fed from a 16 KB PSRAM buffer refilled from the file;
  the whole file is never in PSRAM and the 2 MB cap is gone. A read that
  fails, in the header's walk (`jpeg::Info::readFailed`) or mid-decode,
  is the card's, not the picture's: not remembered as undecodable
  (2026-10-08 review: one in the header's walk read as "not a JPEG", and
  its card copy said "no picture" for good).
- **The console** (3.3.6): `gr`, `gr!`, `gw`, `gb` and `gv` are the
  worker's jobs now; g0 on the card asks a walk and the update step after
  it (the flash builds at once, as before); `gs` adds the scheduler's
  waits (seconds per reason), each job's steps (count, mean, longest), the
  worker's stack's least left and the internal RAM's lowest while a step
  ran, the jobs' counts and the cache's; `gs0` starts the waits, the steps
  and the worker's figures again (L3's figures one condition at a time);
  `gb!` asks the update step with its memory check made to fail (L4.4's
  deferral); `gs`, `gt` and `gl` wait for the worker's step first (they
  read the card's records themselves). New: `gc` (the cache: `gc0`,
  `gc1`, `gc2`) and `gl` (L0's bench; `glw` with the walks), 6.3.
  On the loop task's 8 KB stack (MEASURED, the first device run on N11's
  card, df92c01): `gs` panicked it ("Stack canary watchpoint triggered
  (loopTask)", right after its `[tags] the index's names` line):
  `mptg::check()` put its 3.9 KB Walker on the stack, under `status()`'s
  1.2 KB frame (two records found), over the VFS's and FatFs's reads
  (about 2 KB). The Walker, the records found and `gt`'s path and title
  are in the command's PSRAM `Work` now (about 34 KB while it runs, 29 KB
  before), `gl`'s names and paths in one PSRAM block: `gs` about 4.3 KB
  deep at worst and `gt` about 5.1 KB instead of 8.6 KB (ESTIMATED from
  the image; ARCHITECTURE.md, "The loop task's stack", has each command's;
  610df5a said 4.6 KB for both, its tool not following the tag scanner's
  reads, which `gt` makes inside an ID3v2 or APE tag: the 2026-10-09
  review). Since that review `cardcontract::Container::open()`, under
  every reader of the records, takes 160 B of stack, not 672 B (one 64 B
  buffer; the types seen read again, not kept in a table of 64): the
  boot's compaction with the SD driver's log line on top was about 7.0-7.1
  KB deep, about 1.1 KB left, and is about 6.5-6.6 KB now; the card
  worker's compaction, the same reopen of D on its 6 KB of then, about 5.0 KB with
  the log line, about 1.1 KB left (ARCHITECTURE.md). Each
  command ended with Enter is followed by its own depth: `[console] gs:
  the loop task's stack: N B never used during it (of 8 KB; M B the
  lowest since the boot)` (app/LoopStack paints the stack under the
  console again before it), LOW under 1,536 B.
- **`gs` a piece a loop pass (2026-10-14).** On a synthetic 19,412-track
  card `gs` held the loop 12.4 s (MEASURED: `> library index "s"` at
  1228.143, its D line at 1240.512, nothing of the loop's between: the
  5 s `[stats]` line 16.9 s apart, a gapless join taken 980 ms late): its one
  call checked D whole on the loop task (`find()`: `openDevice()`, the
  walk with HIDX, `File::open()`; then DSTA twice through `BuilderRows`),
  about 3.7 MB through the VFS (2,555 reads on the host's count), and T
  the same way on a transfer card. It reads them a piece a loop pass now
  (`lib/core/TagCheck`, run by `TagConsole::loop()`): units of a few KB (a
  walker step; HIDX's end check 256 entries at a time,
  `Walker::setEndPiece()`; DSTA's rows 2,048 at a time, its CRC checked
  as they pass, `tagstore::RowTally`) until 10 ms have passed, each unit
  whole. The same answers (`test_tag_check` holds them to the one call's
  on valid and broken D and T), the same lines in the same order, D's and
  T's as each check ends, and the `[console] gs:` line after the last:
  the least left over the command and each piece, each painted again
  first (`loopstack::holdLine()`). At 19,412 records the host counts
  23,700 units of 5.2 KB at most, in three reads at most but for the four
  opens (D's header, the walk's begin, `File::open()`, the rows' begin:
  27 to 39 reads each, most of them small ones of the header and the
  section table, within 1 to 11 of the card's sectors), where the one
  call read 3.7 MB in one go
  (a read through the VFS took about 4.8 ms on the device: 2,555 in
  12.4 s). No piece runs while a list moves on a lit screen (the scan's
  slices yield to it too; in the dark none is seen moving: below). Its
  first lines come once the card worker's step under way is taken in, a
  pass at a time (10 s at most, as `waitIdle()` waited before, blocking
  the loop), nothing handed meanwhile, so its scan line's waits are the
  ones from before it, as when it blocked (`CardTasks::holdForConsole()`);
  while it reads, the worker goes on (covers, the walk, the scan) but for
  a new compaction, which would replace `tags.bin` under it (one already
  under way is waited out: below), and the update step stays as asked
  (its compaction and its fence after `gs`'s last line). Its `[card] the
  worker:` line says `up` whenever the worker's task is alive (a step in
  its last 3 s: a scan under way keeps it up) and `not running` once the
  task has ended itself; a step under way is its waits line's `now:`.
  MEASURED the same day, `> library index "s"` to the D line with all
  19,412 rows Scanned (the 20 s lit and 40 s dark ESTIMATED were low):
  32.2 s with the screen lit and 60.5 s dark, paused; 52-54 s lit and
  72-75 s dark while 1-second tracks played (the decoder's reads, a track
  change a second); 13.5 s of flings added 13.7 s; a D with fewer
  Scanned rows reads faster (19.4 s with 2,518, 27.4 s with 12,563). The
  5 s `[stats]` line kept its spacing throughout. A second `gs` meanwhile
  says so and doesn't run. `gt` and `gl` still read in one go (`gt`
  checks D and T whole: seconds at 20k).
- **`gs` never reads under a compaction (2026-10-14).** The same day's
  device run found a false ABSENT: a compaction under way when `gs` came
  (the scan's, 33.1 s; another of 48.0 s) outlasted its 10 s wait for
  the worker, its first lines came at that cap (`now: a step under
  way`), and its check read `tags.bin` as the compaction put the new one
  in its place: `[tags] D /.player/tags.bin: ABSENT, it fails its checks
  (string)` 24 ms after `[card] compaction done`, for a D the next `gs`
  read whole (the blocking `gs` before it had the same 10 s cap; its hold
  stopped only new compactions). Now D's turn (`tagcheck::Turn`) waits
  while one is under way (`CardTasks::replacing()`: from its hand-off
  until it's taken in), a pass at a time, and says so once: `[tags] D
  /.player/tags.bin: waiting for the compaction under way (it replaces
  it at its end): read once it's done`; 5 min at most, then `NOT READ`,
  never ABSENT. A file's check is judged at the pass after its last
  read: a compaction handed since its open (`CardTasks::compactions()`)
  or under way then, or the card mounted again meanwhile (the card's
  guard's count, `sectordisk::guard().remounts`: the file's open handle
  is gone and its reads fail), and its answer doesn't count: the file is
  read again (`... as gs read it: read again`, twice at most). T's turn
  waits for no compaction (nothing in the firmware writes `/.mstream`),
  only a remount sends it back, and it starts afresh whatever D's came
  to. `gs`'s phases are `tagcheck::Gs` (`app/TagConsole` reads and
  prints for it: `tagcheck::GsIo`), so `test_tag_check` runs the
  shipped decisions over a card in memory: `gs` at the device's timing
  and with the compaction's end 1.5 s into the read (the old order says
  ABSENT there, `recsOrder` on the host's zeroed clusters; the new one
  waits and reads the new D whole), the card mounted again under D's
  read and under T's (each read again, whole), a compaction that never
  ends (D not read, T read), and every phase's calls in order. `gt`,
  which reads in one go after the same 10 s wait, says a compaction is
  under way and reads nothing. Checked on the device (2026-10-16, the
  same card, 19adf37): seven `gs` met a compaction (Rescans of 16-64 s
  and the scan's own), each said `waiting for the compaction under way`
  once and then read the new D whole (its epoch 10 to 15 over five
  Rescans), including compactions that ended 1.6-5.5 s after `gs`'s
  first lines; no ABSENT or NOT READ anywhere, and the 5 s `[stats]` line
  kept its spacing (4.96-5.11 s) inside every `gs`. `gt` during a
  compaction said so 10.1 s later and read nothing.
- **A list that can't be seen holds nothing (2026-10-14).** The same
  run: the library update went live with the screen off on Library >
  Albums (off since 1640.4 s), and its save of `library.idx` waited for
  `a list moving` until the screen woke (built 2055.0, the wake 2314.6,
  saved 2319.9; `gs` then counted `a list moving 266.0`). The list,
  reloaded in the dark (`libraryChanged()`), owed its frame
  (`ListView::animating()`: `force_`, or an offset not yet drawn), and
  `Ui::loop()` draws no frame while the screen is dark, so the list read
  as moving until the wake (a fling the screen's going off stopped can
  leave it so too). On main since N10: `Ui::listMoving()` never looked at
  the screen, and every background job (the scan, the walk, compactions,
  the save) waited on it. A modal on a lit screen did the same (the
  fix's review): `Ui::loop()` draws no page under a dialog or a sheet,
  and a fling caught by a dialog that opens by itself (the headphones
  lost, a play that failed) read as moving until it closed, holding
  everything with the screen never going off. Now `Ui::listMoving()` is
  false while its page draws no frame (the screen dark, `identify()`'s
  banner, a modal over it), and the scheduler holds nothing for a list
  in the dark either (`ScanScheduler::listHolds()`, by `In::dark`), nor
  do `gs`'s pieces (`tagcheck::pieceWaits()`). `test_scan_scheduler`
  runs the device's save (handed at once in the dark, held lit), and
  `test_tag_check` a `gs` in the dark with its list stuck "moving"
  (`Ui`'s own rule, the modal's included, is the device's to check).
  Checked on the device (2026-10-16, 19adf37): on Library > Albums, the
  screen off by its timeout, a `gb` built in 11.6 s and saved
  `library.idx` 1.8 s later, the screen still dark; a `gs` in the dark
  then counted no list wait and ended in 59 s; a lit `gs` with 16.3 s of
  flings took 16.4 s longer, counted as `a list moving 15.4`. The modal
  case wasn't run (it needs the headphones lost mid-fling).
- **Sizes (MEASURED, the build).** IRAM unchanged in both builds
  (`.iram0.vectors` 1,028 + `.iram0.text` 124,867 = 125,895 B); internal
  DRAM +472 B (`.dram0.data` 24,328 to 24,440, `.dram0.bss` 32,168 to
  32,528: the worker's handle, the wrapper's state, the sector cache's
  object, a few counters); flash `.text` +76,244 B and `.rodata` +16,668 B
  (1,667,560 to 1,743,804 in both builds; 613,928 to 630,596 in core2,
  613,960 to 630,628 in core2-dio), 93,024 B in all, the app 2.39 to 2.48
  MB, 41% of its slot; `iram_diet`, `cache_guard`, `flash_guard` and
  `version` pass in both. After the 2026-10-08 review's fixes: IRAM
  unchanged, internal DRAM -32 B (`.dram0.data` 24,488, `.dram0.bss`
  32,448), flash +3,308 B in core2 (`.text` 1,746,136, `.rodata` 631,572)
  and +3,332 B in core2-dio (1,746,128 and 631,636), the app 2.49 MB, every
  guard passing. After the 2026-10-09 fixes (`lib/SD`, the card's guard,
  the walk's and the scan's slices, the console's stack line; against
  079d047, both builds the same way): IRAM +16 B (`.iram0.text` 124,883:
  FreeRTOS's `pxTaskGetStackStart()`, which the IDF links into IRAM, for
  app/LoopStack; no `IRAM_ATTR` of ours), internal DRAM +80 B
  (`.dram0.bss` 32,584, `.dram0.data` 24,552 unchanged), flash `.text`
  +744 B (1,759,008) and `.rodata` +1,608 B (638,952 in core2, 638,984 in
  core2-dio), the app 2.51 MB, every guard passing. After that day's
  review's fixes (the restarts through `restartNow()`, the guard's
  re-begin, `walkListsCard()`, the verified flag, `Container::open()`'s
  frame; against c465f15): IRAM and internal DRAM unchanged, flash
  `.text` -36 B (1,758,972) and `.rodata` +96 B (639,048 in core2,
  639,080 in core2-dio), the app 2.51 MB, every guard passing. PSRAM
  (from the code; L0 and L3 measure): the cache 135,168 B on the card; the
  walk about 98 KB while it runs (110 KB since the r3 fixes: KnownD's
  16 KB); the scan about 85 KB and its View's merge memory (about 74 KB at
  32 chunks since the r3 fixes, 53 KB before: 3.3.7); a compaction
  115 KB (66 KB before); the lister's `FIL`, `FF_DIR` and `FILINFO` about 4.5 KB;
  Library's root (about 4 KB), overlay and run (about 7 KB); CardTasks
  about 2 KB.
- **Not as 3.2-3.4 said:** the update step's build and save ran on the
  loop (above: N12 moved them to the card worker, and set ScanScheduler's
  `build`, `save` and `updating` inputs, 3.9); on the flash fallback
  nothing of the records exists (no D, no walk, no scan: today's signature
  walk), not the POSIX walk 3.2.3 kept for it; `queue.txt` keeps its own
  write-aside rule, not 2.12.6's twins; the DJNB check is never asked (no
  AutoDJ engine yet; since 2026-10-13 the job is gone and the engine is
  built: 3.4.2, docs/AUTODJ.md). (N12's review found the compaction's
  frame 13 KB deep on the 6 KB card worker: fixed, 3.9.)
- **Proven on the host:** `test_card_jobs` (12 tests): every row of
  3.2.2's table and `matches()`'s inputs; the root's election, T against
  its COMP entry, LIBR, the plan; a hand-filled card (tagged corpus files
  among noise) walked, scanned once each, compacted and built into an
  index of their tags, then an unchanged boot that opens no file, then a
  hand-copied album walked and read alone; the walk's files new to the
  index; the loop's sources (a file named at its f_stat size and time,
  the rest not reading it again, a gone file skipped); the chunk's
  appends, a full journal's refusal and the compaction after it with
  nothing lost; a file changed or gone after the walk, then a Rescan; a
  transfer card (no scan, the build from T, Verify finding the one bad
  qfp, Rescan everything); a T whose STRS fails its CRC walked again
  without it; and since the 2026-10-08 review a card that refuses writes
  (a walk's failed merge handed once, the refused chunk offered again
  only after `retryMs`, a refused read no news for the update step) and a
  rest that ends on a pulled card (`restFailed`), the soft inputs a build
  that left the journals out saves, T's record count; and since
  2026-10-09 N11's synthetic card's walk (its shape as the device walked
  it, `test/fixtures/synthcard/walk-shape.txt`, the names made up: 2,591
  folders, 19,410 audio files) at 2,593 steps where the old steps give
  the device's 7,774, in 432 slices of 18 ms at 3 ms a listing, the
  unchanged card's the same with nothing written, and a cut after the
  listing under way; and the scan's slices (two 8 ms files a slice, 18 of
  1 ms, the list's 32 in a 60 ms one, the cut after the file under way, a
  loop source's file a step of its own, each file listed for the loop);
  and since the 2026-10-09 review a `gv` in one 60 ms slice that reaches
  the rest's end (each file flagged verified, not read; `gr!` after it
  read, not verified), `gr!` during a slice ending it after its file (the
  next from D's first row), and the jobs begun again after a remount
  keeping the journal's news for the update step (and an update step's
  mark, and a chunk that waits). `test_sector_cache`
  (the wrapper's rules, `CachedDrive`: a mount clears, a write with the
  cache off drops, on again starts empty, verify, the deferred reset),
  `test_fat_model` (a card swapped under the wrapper: FatFs's own remount
  reads the new card, and a write there leaves the image FatFs without
  the cache leaves; without the clear it fails), `test_library_index`
  (`peek()`, `clearPending()`, the kept track block), `test_library_builder`
  (`trackSlots()`), `test_thumbs` (`parseFile()` against `parse()`, its
  failed reads), `test_ui_library` (`gc`, `gl`, `gs0`, `gb!`),
  `test_playback` (`seeks()`). Since 2026-10-09: `test_sector_cache` also
  writes a refused write again once, tells cards apart part by part of
  their identity, and refuses another card's writes until `remember()`;
  `test_fat_model` also takes a clone for the same card (the swap above),
  write-protects another from the call that found it (its image
  untouched, FatFs never asking the disk for a write, the first card back
  refused too) and writes the same card back as before (an open file
  gone); `test_sd_busy` runs the SD driver's busy rules against a
  bit-level model of the card's line (the stock wait sends commands to a
  busy card and takes 0x01-0x7F for their R1s; the patched one never
  does). Not on the host: FatFs on the card, the SD driver, the task, the
  UI; 6.3.1 lists what the device batch checks.

### 3.9 As built (N12): LibraryUpdate, the build on the card worker

The boot decision and the update step (3.2.2, 3.4.2) are one portable
state machine, `lib/core/LibraryUpdate`, host-tested like `IdlePolicy`
(`test_library_update`), and its glue: the build and the save are card
worker steps, the loop goes on behind a fence. Built for `core2` and
`core2-dio` with every guard, **not flashed**. What the code decided where
3.2-3.4 left room:

- **The files.** lib/core: `LibraryUpdate` (the boot: `library.tmp`
  settled with a whole-file check, the marker, `library.idx`'s header,
  `libraryboot::decide()`'s table, then the load, the build from the
  records or the walk, the save, the marker's removal; the update step's
  phases, the safe point, the memory check, the deferral, the build and
  the save as steps), `QueueRemap`'s `Carry` (N3's remap in two halves),
  `PlaybackController::setFenced()`, `TrackCatalog::Held`,
  `ThumbCache::release()`, `EntryStart::rekey()`, `librarytext::Sources`
  and the Output tab's texts. src: `app/Library` (the card's boot and the
  fence's readers; N10's `buildCard()`, `saveCard()`, `roomToBuild()` and
  `deferToBoot()` are `LibraryUpdate`'s now), `app/CardTasks` (the phases
  each pass, the Build and Save steps), `app/QueueStore`
  (`remapBegin()`/`remapFinish()`), `main.cpp` (the fence: `enterFence()`,
  `leaveFence()`, what the loop shows meanwhile), `ui/Ui`, `ui/Thumbs`,
  the Library and Queue pages, `ui/OutputPage` (the Library row).
  `libraryboot` (3.2.2's table) stays where N10 put it: the boot calls it.
- **The boot** (`LibraryUpdate::boot()`, before the UI, as N10's but
  portable): one call does what `Library::beginCard()` did after opening
  the card, and returns what it did for the log lines (6.3.1's are
  unchanged, and one more: `library.idx ... (library.tmp taken: a cut fell
  mid-save)`). The walk of a card with no records is the caller's
  (`Config::walk`: the firmware's VFS walk; `test_library_update` walks
  FakeFat's tree). The marker's build out of PSRAM on the boot's fresh
  heap (N10 left no library then, on every boot: the marker stayed, and
  no update step could build it either), `library.idx` matching the card:
  it is loaded as the Load row would (`Booted::loadedShort`), the marker
  removed, and this session's short memory checks end their steps without
  writing it again (`Step::markerSkipped`, no toast; `gb!` still writes
  it). A build that met a read error (`Booted::readErrors`: the card?) is
  saved with the journal's sequence `kJournalsLeftOut`, as one that left
  records out: the next boot loads it soft-stale and rebuilds. A boot that
  must build (no `library.idx`, the marker) while D doesn't list the card
  (no T in use, D never walked: only what the scan read after a failed
  first walk) walks /music instead, every file Pending (2026-10-09).
- **The update step, pass by pass** (`update()` with the worker's, the
  jobs', the player's and the memory's state; `Out` says what to hold and
  what the loop does now, each once):
  1. **Asked** (`ask()`: the scan's end, U11, `gb`, `gb!`, g0's walk): the
     scan and new walks hold; a walk under way goes on to its end; the
     journals are compacted (the worker's Compact step; one that fails
     leaves the build to `tags.bin` alone, as N10's); with the worker
     free, the safe point holds (a restart asked counts as none, whichever:
     the format's, a CPU speed's, the loop's, `powerchoice::restartAsked()`:
     its pause would make one, and the restart would wait for the build),
     the worker's task is there (`Out::wantWorker`: `CardWorker::ensure()`
     makes it, since it ends 3 s after its last step, and keeps it to the
     build's hand-off; no internal RAM for its 7.5 KB stack and the step
     waits here, the index as it is, never behind a fence whose build
     can't start), the card answers (`/music` exists, T and D open: a
     pulled card fails the step here, `Do::Failed`, the index untouched),
     the card's records list it (`recordsListCard()`, 2026-10-09: T in
     use, or D walked; else `Do::Failed` with `Step::unlisted`, the index
     untouched, and before the memory check, so `gb!` writes no marker
     whose boot would build those files alone: a failed first walk, then
     the scan's records compacted into D, made N11's 19,410 tracks 204),
     then the memory check (N10's, with Thumbs' pools counted too: the
     index, the queue's entries and the pools, about 315 KB, go before the
     build). Short, or `gb!`: the marker, `Do::Deferred` and the toast
     (not after a boot whose own marker build ran short: above).
  2. **The fence** (`Do::Fence`, one pass, `main.cpp`'s `enterFence()`):
     the queue as it is kept for the loop (`Frozen`: its position, size,
     keys and versions, the sleep timer's last-of-queue and last-of-album);
     `QueueStore::remapBegin()` (`queue.txt` flushed, the queue's memory
     given back, the player fenced; a card that refuses `queue.txt`: the
     queue's text in PSRAM instead, held through the build, so only up to
     what the memory check had to spare, `LibraryUpdate::spare()`);
     `Library::fence()` (the playing track's names copied, the catalog
     without its index); Thumbs' pools lent; `CardTasks::fenceUp()`: the
     scan's View closed, its chunk out, its memory back, and the old index
     cleared (`fencedUp()`; its track table's block kept for the build,
     N10's `keepTrackBlock()`; `index()` nullptr from here); the fence's
     own PSRAM low window from here (3.5); then the UI's
     lists to their line (after the clear: they count no rows, so the
     "Updating the library…" line shows, not the old index's rows drawn
     blank). The queue can't be carried (no PSRAM for the carry, or its
     text over the spare): nothing is given back (`Carry::begin()` false,
     the queue as it was), `cantFence()`, deferred to the boot as a short
     PSRAM.
  3. **The build** (`Out::build`: ScanScheduler hands `Job::Build` at
     priority 1, before anything, a moving list included): on the worker,
     T and D opened there (their `FIL`s in PSRAM; the opens' 512 B
     long-name buffer on its stack), `LibraryBuilder` as N10 ran it, a T
     that fails at its end restarts from D alone (3.4.1) and is left out
     for the session, a card with no records walks `/music` through the
     same VFS walk as the boot's, the inputs to save taken at its end. A
     read that fails (the four files watched: the walkers say `Why::Io`,
     but D's rows and its folders' facts read on without a word, and a
     builder that restarts without both says "no records") is the card's,
     pulled or failing, not a file's checks: on D's files, on T where the
     card failed it, or on T past its end with no whole build from D after
     it, the step fails (`Step::cardGone`, `readErrors`: nothing walked,
     which on a pulled card gave an empty library and "Library updated",
     nor saved, which after a glitch the card came back from put a
     path-named index over `library.idx`; T not marked bad). The last
     `library.idx` is loaded again at once, behind the same fence
     (`Step::reloaded`; else no library until the next boot or Try again),
     so the library, the queue and its position come back with no restart
     and nothing for the next step to ask until the journal moves (its Pending
     flags may move it: at most two such steps a session, above). (Until
     2026-11-02 one read of T with D read whole saved the build from D alone,
     every file T lists under its path, over the library that had their
     tags, and a sector of T that stayed bad kept it so.) A read past T's
     end with D read whole: the build from D alone stands, T is tried again
     next time, and the save marks it as records left out (the next boot
     loads it soft-stale and its scan's end reads T again). Another card put in
     during the step is write-protected from the remount that finds it
     (3.8's guard): the save can't reach it, and the loop restarts.
  4. **Live** (`Do::Live`, one pass, `leaveFence()`): the catalog's index
     back, `CardTasks::live()` (`lived()`: the index readable; the jobs
     start over with it; "Library updated"), `remapFinish()` (`queue.txt`
     read back with the new ids, a line the library doesn't list dropped
     only when the card says it's gone: 3.2.2; the player unfenced and told),
     `sleepEntry` re-keyed when the same file plays on, the lengths
     learned forgotten, Thumbs' pools back, `libraryChanged()`.
  5. **The save** (`Out::save`: `Job::Save` at priority 0, 1 while the
     screen is dark since the r3 fixes, under the background work's
     yields but not the battery floor; covers may run before it): `library.tmp` written, 2.12.6's `replace()`, then the
     marker removed if one is on the card (a deferral's earlier in the
     session included); `Do::Saved`.
  From the fence to the save's end `Out::updating` holds the walk, the
  compactions, the scan and the DJNB check (gone since 2026-10-13: 3.4.2;
  ScanScheduler's `updating`
  input: a compaction asked meanwhile, `gr`'s or the journal's, runs
  after the save), and `Out::libraryWrite` holds IdlePolicy's
  `LibraryWrite`. ScanScheduler's `build`, `save` and `updating` inputs,
  which N10 never set, are these. A boot that loaded a soft-stale index
  asks for the step at the first scan's end after its walk, even with
  nothing to scan (`CardTasks::begin()`: N10's `scanOver_` started true,
  so a card with no scan work, a transfer card after a cut mid-build say,
  never rebuilt it).
- **The fence's span** is `fencedUp()` to `lived()`: the pass that puts it
  up still reads the old index (the queue's flush names its paths, the
  sleep timer's last-of-album reads it), the pass that takes it down reads
  the new one after `lived()`. Between them `Library::index()` is nullptr
  and the catalog has no index: every reader on the loop sees "no library"
  by construction, as at a boot with none (the pages, Thumbs, the scan's
  sources, the console), and `test_library_update` checks it at every
  read the build makes of the card and every block it takes.
- **What the loop shows behind the fence** (`AppState::libraryFenced`):
  Now Playing keeps its track (the snapshot's queue fields are `Frozen`'s,
  the time the backend's) and its names (`TrackCatalog::Held`, taken
  before the fence: title, artist, album, its artist line, year, length;
  no path); the Library and Queue lists show "Updating the library…" (the
  Library tab back to its root, its sheets and jump grid closed; the
  status line says "Updating library…" from the moment the step waits
  only for the safe point or the worker to Live); covers are the
  placeholder. The tab bar and the sleep timer read `Frozen`; the buttons'
  "nothing to play" too (B pauses).
- **The player behind the fence** (`PlaybackController::setFenced()`):
  the queue is empty and the catalog has no paths, so it reads neither:
  no heard join is taken (the backend keeps it), no word on what follows
  goes (the backend keeps the one it had), `update()` does nothing. The
  actions find no queue and do nothing, but pause and resume of the held
  track: the listener can always stop the sound. After the fence,
  `queueReplaced()` takes a join heard meanwhile by its entry's path (the
  `Offered` word keeps its path's FNV-1a, since every key and id changed;
  the same file next also keeps its token, so a decode-ahead isn't cut),
  and a track that ended inside the fence with nothing joined (the build
  outlasted the safe point's margin with gapless off, the timer's end, the
  queue's end; or a paused track resumed near its end) **starts
  nothing**: the entry after it is cued at 0:00, paused (stopped at the
  queue's end with repeat Off), and a play starts it (`fenceStops()`,
  logged). With gapless on the next track joins as it would, and plays on.
  A play pressed inside the fence on an entry the backend doesn't hold
  (stopped, or cued at 0:00: `PlaybackController::playStartsEntry()`)
  starts nothing, since it needs a path: since the r3 fixes it says so
  ("[lib] the library is updating: play waits", the note), where it was
  ignored without a word (the 2026-10-09 run's L4.7b pressed it, nothing
  played, nothing ended, and the runner took the missing line for a
  failure). B, the console's space and the UI's play go through it; the
  headphones' keys and the play gate still toggle directly.
- **What waits** (`waitsForLibrary()`: a note, "Updating the library: a
  moment"): the UI's next, prev, shuffle and Shuffle all (the seek bar
  shows no knob: the catalog has no path to ask), the Queue tab's edits
  (no Edit offered, its size being `Frozen`'s; a selection open at the
  fence ends; the bar's Remove, Play next and Clear refused with the
  note; `PlaybackController` refuses the queue's edits behind the fence
  too: its Clear queue stopped the music, cleared nothing, and the queue
  came back whole after), the console's `n`, `p`, `l`, `i`, `b`, `q`,
  `R`, `G`, `g` and `j` (`g` and `j` until the save's end: `gs` would
  wait for the worker's build); the CPU speed's restart while
  `LibraryWrite` holds (`powerchoice::cpuRestartDue()`: it was asked
  before the fence, the pause made the safe point, and it cut the build
  3 s later; now it waits, and an update step asked meanwhile waits for
  it).
- **The safe point** is N10's, and a play waiting for the headphones
  isn't one (its start would need a path). The last seek's time is the
  machine's (`In::seekSeq`). Since 2026-10-09 (run 4, B2) its length
  follows the pause (3.4.2's "MEASURED ... run 4"): `safeLeftMs()`, the
  longer of the last whole build's fence (`lastPauseMs()`, kept from the
  pass that says `Do::Live`) and `pauseFor()` the index's tracks, plus
  5 s, 20-30 s.
- **The Output tab's Library row** (3.3.6; it fits the budgets: Sizes
  below), before About: "Library: 19,410 tracks" (Body; "19,410 tracks"
  when that doesn't fit), where their names come from
  (`librarytext::sourcesText()`: "18,000 from the transfer, 1,400 read
  here, 10 without tags", then "18,000 transfer, 1,400 here, 10 none",
  then "99% tagged", the longest that fits; "names from the files" when
  no track has a record), counted once a build or a load (the index's
  build stamp); "tags need a card" on the flash, "updating…" behind the
  fence. A boot that holds the card jobs (3.2.2) shows the sources, the pill
  dim, and a tap says "Card read failed at startup: restart to try again".
  Its "Rescan" pill (68 px: its one word) opens a dialog, "Rescan
  tags?", whose Rescan is `gr`'s (`CardTasks::rescan(false)`: the
  device's own records only) and a toast, "Reading the tags again"; the
  status line then counts the scan.
- **Not as 3.2-3.4 said:** AutoDJ's maps, its join and the DJNB check
  aren't there (no AutoDJ engine yet; since 2026-10-13 the maps and the
  join are, released at the fence and joined again after the Live step
  while Auto DJ is on, and the DJNB check is gone: 3.4.2, 3.5); the queue
  is carried by N3's
  `Carry` (its read pre-sized from the file's header, as 3.4.2 asks), not
  `restore()`'s code; with no records at the step (an update asked before
  the boot's walk made D) the walk runs on the worker, not the loop.
- **Sizes (MEASURED, the build; against b2c633c built the same way).**
  IRAM unchanged in both builds (`.iram0.vectors` 1,028 + `.iram0.text`
  124,867 = 125,895 B); internal DRAM +112 B (`.dram0.data` 24,488 to
  24,552, `.dram0.bss` 32,448 to 32,496: the fence's `Frozen` copy, the
  Library row's counts, the player's fence and its words' path hashes, a
  few pointers); flash `.text` +8,320 B (1,746,128 to 1,754,448 in both
  builds) and `.rodata` +4,236 B in core2 (631,588 to 635,824) and
  +4,268 B in core2-dio (631,620 to 635,888), the app 2.49 to 2.50 MB
  (`firmware.bin` 2,606,016 to 2,619,520 B in core2), 42% of its slot;
  `iram_diet`, `cache_guard`, `flash_guard` and `version` pass in both.
  The review's fixes, against 3ae7cb6 the same way: IRAM and internal
  DRAM unchanged, flash `.text` +1,484 B (1,755,932 in both builds) and
  `.rodata` +1,024 B in both (636,848 in core2), `firmware.bin` 2,622,240 B
  in core2; every guard passes. The r3 fixes (after the 2026-10-09 device
  run: the compaction's and the save's card commands, `cc::Stream`'s
  whole-sector refills, `idsort`, the fence's own PSRAM lowest and the
  failed-allocation hook, the dark priorities, the walk's 250 ms dark
  slices and KnownD's 16 KB, the play that waits), against 6c2a928 built
  the same way: IRAM unchanged (`.iram0.vectors` 1,028 + `.iram0.text`
  124,883 in both builds; no `IRAM_ATTR`); internal DRAM +32 B
  (`.dram0.data` 24,552 to 24,568, `.dram0.bss` 32,584 to 32,600: the low
  window's state, the failed allocations' count, the IDF's monitor); flash
  `.text` +340 B (1,758,972 to 1,759,312 in both builds) and `.rodata`
  +368 B in core2 (639,048 to 639,416) and +384 B in core2-dio (639,080 to
  639,464), `firmware.bin` 2,627,856 to 2,628,688 B in core2, the app 2.51
  MB (42% of its slot); `iram_diet`, `cache_guard`, `flash_guard` and
  `version` pass in both. The r3 review's fixes (the kept `tags.tmp`, the
  low window after the frees), against dbfae3e, both built clean: IRAM
  and internal DRAM unchanged; flash `.text` +124 B (1,759,312 to
  1,759,436, the same in both builds) and `.rodata` +256 B in core2
  (639,432 to 639,688), `firmware.bin` 2,628,704 to 2,629,088 B in core2;
  every guard passes in both. Run 4's fixes (e2ec85c: the console's shown
  names, blank values naming nothing, the safe point that follows the
  pause, PSRAM's lowest from `setup()`, HIDX's sort in the idle buffers
  and each compaction's line), against 062bd1f, both built clean: IRAM
  unchanged (`.iram0.vectors` 1,028 + `.iram0.text` 124,883 in both
  builds; no `IRAM_ATTR`); internal DRAM +8 B (`.dram0.data` 24,568 to
  24,584, `.dram0.bss` 32,600 to 32,592: `diag`'s floors, set to
  `UINT32_MAX`, move to `.data`); flash `.text` +1,776 B (1,759,436 to
  1,761,212 in both builds) and `.rodata` +608 B in core2 (639,688 to
  640,296) and +640 B in core2-dio (639,720 to 640,360), `firmware.bin`
  2,629,088 to 2,631,568 B in core2 (2,629,120 to 2,631,632 in core2-dio),
  the app 2.51 MB (42% of its slot); `iram_diet`, `cache_guard`,
  `flash_guard` and `version` pass in both. Run 4's review fixes
  (7ac43ef: the sort keys past leading White_Space, `g`'s artists line,
  `gs`'s 224 B line, the scroll lab's since-boot low), against 70d43e4
  (core2) and e2ec85c (core2-dio), both built clean: IRAM, internal DRAM
  and `.rodata` unchanged; flash `.text` +56 B (1,761,212 to 1,761,268
  in both builds); `firmware.bin` 2,631,600 to 2,631,680 B in core2
  (2,631,632 to 2,631,712 in core2-dio); the four guards pass in both.
  PSRAM (from the code): `LibraryUpdate` and its step about 0.4 KB, the
  held names about 1 KB, the carry about 0.1 KB, and when the card can't
  take `queue.txt` the queue's text through the build (up to about 400 KB
  for 5,000 long paths, only within `spare()`: the memory check counts
  the queue's entries as freed, not this); lent to the build and given
  back: the queue's entries (up to 120 KB) and Thumbs' pools (315,952 B).
- **The card worker's stack (MEASURED on 6c2a928, 2026-10-09; the r3
  fix).** The build's deepest path is its views' sort at the end
  (`LibraryIndex::finish()`, `buildViews()` 640 B), and on N11's card it
  went to libstdc++'s depth limit: `gs` said 784 B left after a build
  (5,360 B used of the 6 KB), and 804 B in a life that compacted, built
  and saved (the build's too: a compaction alone left 2,228 B). The
  estimate (about 2.7 KB typical, 4.5 KB at worst) took 30 levels for
  the rare case and left out about 0.8 KB (`LibraryBuilder::build()` and
  `finish()`'s frames, the task's entry, the 256 B under the sort's
  comparator, FreeRTOS's coprocessor area and an interrupt's frame). It
  is the normal case here: the builder adds the tracks in the records'
  canonical order, the names' bytes, and the views compare them by
  textfold's order, so a lowercase or accented first letter (33 and 2 of
  the card's artist folders) sorts after 'Z' in one and near the start in
  the other. Each view's input is sorted with a tail of small keys, which
  drags libstdc++'s median-of-3 pivot to the low end at every partition:
  each peels off one folder, and libstdc++ recurses into the right part
  every time, 29 frames of 112 B (3.2 KB) at 19,410 ids. Frames from the
  device's ELF and the counted depth on N11's order add up to about 5.3
  KB, within 60 B of the measure. **The fix:** `lib/core/IdSort` sorts
  the views (all six of `buildViews()`'s sorts): the recursion takes the
  smaller part and the loop the larger, so at most lg(n/16) + 1 frames
  (12 at 20k, 13 at 64k; 128 B each on xtensa, `-fstack-usage`); Tukey's
  ninther above 128 ids; the heap after 2 lg n partitions on a path; one
  insertion pass at the end. Every view's comparator ends with the ids'
  own order, so the views and `library.idx` are std::sort's byte for
  byte (`test_id_sort`: equal on seven shapes up to 65,535 ids, the
  frames bounded, the compares near n lg n; the library suites
  unchanged). On N11's order it takes 9-10 frames and about a third of
  the compares. ESTIMATED: the build about 3.3-3.6 KB used, 2.5-2.9 KB
  left, and the compaction's 3.9 KB the worker's deepest again; with an
  SD driver's log line on top of the compaction about 1.0 KB left, as
  before (ARCHITECTURE.md). The worker's stack stayed 6 KB then (7.5 KB since 3.8's device check). A boot that
  builds the index (the marker, a missing or v5 `library.idx`) runs the
  same sort on the loop task's 8 KB: about 6.2 KB used before, about 4.4
  KB now (ESTIMATED). The save about 1.5 KB (`save()` 368 B, a rename's
  640 B and FatFs's 512 B long-name buffer).
- **The compaction's stack (found by this review).** The same build put
  `TagStore::compact()` at a 13,360 B frame: `new (p) CompactWork()`'s
  value-initialization made xtensa's GCC build the 13 KB object on the
  stack and copy it into its PSRAM block. The compaction is a card worker
  step since N10 (6 KB) and the boot's ran on the loop task (8 KB): the
  first compaction on the device would have overflowed either. Now the
  block is zeroed and the object default-initialized in place (the same
  meaning): 944 B; `DeviceCheck` (`tags.tmp`'s check at the boot) the same
  way, 4,672 B to 64 B. The largest frames left in our code that the
  firmware links are the console's (`gt`'s `mptg::check()` 3.8 KB, `gt`'s
  dump 1.3 KB: the loop's) and TagScan's 1.3 KB (the worker's scan, 3.3.4's
  budget).
- **Proven on the host:** `test_library_update` (14 tests, like
  `test_idle_policy`: the scheduler, CardJobs on FakeFat's trees and the
  records and `library.idx` on CutFs, a worker whose steps take passes,
  the loop's catalog): the safe point and the memory check at their
  edges; every row of 3.2.2 with real files (no records: walked, all
  Pending; matching: loaded, soft-stale when the journal moved; the
  marker: built, removed; another identity, `/.mstream` gone: from T and
  D, from D; v5, unreadable, missing: built, or walked with no records;
  NoMemory); `library.tmp` whole and taken, torn and removed; a deferral
  (short PSRAM, `gb!`, no PSRAM to carry the queue) then the boot that
  builds, and a deferral then memory in the same session; a track near its
  end (19,999 ms left, the
  next track's unknown length, a seek's 2 s) and a play waiting for the
  headphones; a compaction, a Rescan and a walk asked during a build,
  each after the save; a T whose strings fail at its end (the build from
  D alone, T out for the session, the next boot's load and the marker's
  build alike); a power cut at every step of an update, with and without
  a marker, each way a card comes back (InOrder, LoseUnsynced, Torn): a
  whole library every time, old ones soft-stale and rebuilt, `library.tmp`
  taken when the cut fell after its sync, no chain freed under another
  entry; the fence at every read and allocation of the build; the
  phases' order, LibraryWrite's span, and a pulled card failing before
  the fence; the review's three more: a card that fails while the build
  reads it (pulled, or one read of D or T: nothing walked or saved, T not
  marked bad; one read: the last `library.idx` loaded again at once; pulled:
  no library until the next boot, which loads it, or Try again), the worker's task before
  the fence (no internal RAM: the step
  waits, the index untouched), and the marker's build out of PSRAM at the
  boot (loaded instead, the marker gone, not written again that
  session; `gb!` writes it); and `spareOf()` at its edges. Since
  2026-10-09, a failed first walk (its `walk.jnl` write refused), the
  loop's sources scanned, then the update step: it refuses before its
  fence (and `gb!` writes no marker), and the index keeps every track,
  where the investigation's host test went from 6 tracks to 2; a boot
  that must build from that D walks /music; the walk that lists the card,
  then the update step with every track and the scanned tags. Since that
  day's review the same test checks `walkListsCard()` along it: false
  from the boot (no records: `recordsListCard()` true, the build would
  walk /music) through the failure and the scan's chunk, true once a
  walk is there to merge and after the build (D walked).
  `test_gapless_player` (4 more): every id renumbered behind
  the fence with the join after it kept (one play, no cut); a join heard
  inside the fence taken after it by its path; a track that ends inside
  the fence with nothing after it starting nothing (cued paused, or
  stopped at the queue's end); only pause and resume acting inside it,
  the queue's edits refused. `test_queue` (the remap in two halves,
  through the file and through memory, and a queue it can't carry: over
  the spare, or no memory, nothing given back), `test_power_choices`
  (the CPU restart waits for `LibraryWrite`), `test_thumbs` (the pools
  lent and back), `test_ui_library`
  (the held copy; the Library row's and the fence's texts),
  `test_sleep_timer` (`rekey()`). Not on the host: the task, FatFs on the
  card, the UI, `CardTasks` (the soft-stale index at the scan's end, the
  worker kept to the hand-off); 6.3.1's L4 lists what the device batch
  checks. Since the r3 fixes: `test_card_io` (the card's commands on the
  host FatFs model, 3.3.7: a 20k scan's 8 compactions, a tenth or fewer of
  their writes single-sector, none over 8 sectors, 3 syncs each, their
  reads bounded; D byte for byte the same with 2026-10-08's buffer sizes,
  odd ones and unaligned pieces; `library.idx`'s save, a tenth or fewer
  single-sector writes, the same bytes; KnownD at the worker's 16 KB and
  the update step's build reading whole sectors), `test_id_sort`
  (`idsort` against `std::sort` on seven shapes to 65,535 ids, its frames
  bounded; names in the records' byte order sorted by textfold),
  `test_scan_scheduler` (a compaction and the save level with the loop
  only in the dark, the DJNB check never; the model too; the DJNB
  check's cases went with the job, 2026-10-13), `test_playback`
  (`playStartsEntry()`), `test_tag_store` (the compaction's memory at the
  firmware's buffers, under 120 KB).

### 3.10 As built (B14): the play log

2.20's writer, for 0.14.0: `lib/core/PlayLog` (portable, host-tested in
`test_play_log`) and its glue, `app/PlayHistory`; `device.txt` says
`history=1` (2.15). Built for `core2` with every guard, and **run on the
Core2** in 0.14.0's pre-release checks (docs/RELEASE-0.14.0-CHECKS.md
section 2, 2026-11-10, main's code at 218822a, the spare card, silent
mode): a boot on an NVS earlier builds wrote kept the epoch, the seq and
the boot count, and the log went on from the next seq; plays were written
in 14.8-16.6 ms; tracks under a second weren't logged. The device check
at this section's end (V2) didn't run as a whole: not the card pulls
(its step 5), the idle power-off on battery (step 4) or Bluetooth (that
document's section 5). (This said "not flashed" until the listening
stats' S1 corrected it, docs/LISTENING-STATS.md 1.1.) The listening stats
change the log's boot scan, its seq rule, its trim and its rotation: 3.11.
What the code decided where 2.20 left room:

- **A play** is `PlaybackController`'s (`setPlays()`, its class comment):
  it begins at each start of the current entry from 0:00 or a start
  point (a pick, a skip, a restart, a resume point's start, Repeat One's
  loop, a wait's release) and at each gapless join heard; a seek, a pause
  and a wait on the same entry go on with it. Its end says the outcome:
  a natural end or a join Completed; the listener's move to another
  entry or back to 0:00 (next, prev, a pick, a cue, a Play, a Remove or
  an Undo of the current entry, a seek to 0:00) Skipped; anything else
  (stop, Clear, a failure, a library update that took the track away,
  a power-off or restart) Stopped. A start that fails with the card out
  (the card hold, 3.8) is one of those: its play ends Stopped when the
  backend lets go, one a seek went on with too, with what it had played,
  and each of the hold's tries begins a play that ends the same way, so
  none is open while nothing is held (one left open would go on at a seek
  on the entry the hold left paused, dated from the try). Plays of under
  1 s of audio aren't
  logged (2.20.5's MAY), nor the built-in tracks, nor files on the flash.
- **playedMs** is the backend's position's steps while playing, each
  counted when it moved no more than the board's clock did (plus 500 ms),
  so a seek's jump, a step back and a start not taken up yet
  (`positionKnown()` false) count nothing; the clock's time while it
  isn't playing is no part of that allowance, so a seek while paused, or
  right after, as long as the pause was, counts nothing either (it did:
  the review's FP5); a Completed play adds what its
  last look didn't see of its length (at most 2 s). **durationMs** is the
  backend's length, else the catalog's hint. **pauseCount** counts the
  passes that found it Paused after Playing. **source**: Auto DJ's mark
  on the entry 3, else the queue shuffled 2, else 1. **generation** is
  the root's the boot read (`Library::root()`; 0 none). **pathHash** is
  the library's path's (`cardcontract::pathHash()`); **size** and
  **fatTime** are `f_stat`'s at the write. **startedAt** is
  `boardclock::at()` of the play's monotonic start at the write (0 while
  the clock is unset: B13's `@time` or the RTC), **clock** the clock's
  source then, **uptimeMs** the monotonic start mod 2^32.
- **When it is written.** On the loop task, never on the audio's: a play
  waits (at most 32, 10 KB of the Tracker's PSRAM; past them the newest
  is lost and counted. It was 8: a track of 7 s or less never opens the
  gate below, a start's 2 s and its last 5, so a run of interludes waits
  whole, and the ninth was lost) until
  `WriteGate` lets the loop touch the card: not within 2 s of a start or
  a join (the backend's `trackSeq()`), not while a start isn't taken up,
  not from 5 s before the heard track's end or while the decoder reads
  the next one ahead (the gapless window), not with the PCM ring under
  half while playing, not within 5 s of an underrun (ESTIMATED; the
  device check measures it), not while a list moves or the Library's
  search works on its page (`Ui::listMoving()`, as for the card worker:
  the loop draws its frames), nor while a finger is on the glass
  (`Input::touching()`: until it lifts, or has rested still 15 s). Then
  one slot a pass: the seq to NVS
  (`plays`/`seq`, nvslayout's schema 6), the append and its `f_sync`.
- **The boot** (`setup()`, after Auto DJ): NVS's ids (a new epoch from
  `esp_random()` when there is none), the deviceId from
  `esp_efuse_mac_get_default()`, the cut-rename rule (2.20.2), the root's
  ACKS (`msmf::readAcks()`: found by type in the directory, checked on its
  own; `cardroot::Root::acks`, at most 16 entries kept, this board's
  first: `Library::openRecords()` reads the root with the board's id, so
  other boards' rows sorting before it never crowd out the ones its log
  trims by; the boot's `[plays]` line gives the rows, this board's, and
  any left out). Then the boot's scan, a piece a pass behind the same
  gate (4 reads of 2,560 bytes, five whole sectors each): every valid
  slot of `plays.jnl`,
  `plays.1.jnl` and `plays.2-9.jnl`, for the boot rules (2.20.4) and the
  trim (2.20.2; only with ACKS). A new epoch with no ACKS reads nothing
  (0.14.0's; with the listening stats every boot reads, 3.11).
  The boot count goes to NVS at the scan's end, before any slot.
- **A remount** of the same card (the card guard's, 3.8; whatever
  follows it, a restart's flush included): the cut-rename rule again
  (`Journal::remounted()`), and while no slot has been asked for this
  boot, the boot's scan again from its start. A file the scan held open
  across the remount reads nothing more (FatFs's mount changed), and a
  scan that ran while the card was out found no file; the scan again
  comes to the same boot count (NVS's at the mount, not one more) or a
  higher one, and the same trim. After a slot, only the rule. **A rename
  the card refuses** at the rule (not all nine twin names taken) holds
  `plays.jnl` back only until one takes: each try of a slot asks it
  again first (the play it can't place waits its three tries, then is
  lost, said so: `the card refused the rename`); a remount settles
  again, so a log blocked before a disk check goes on with the same card
  back, and a play that waited is tried at once.
- **The card's guard** (3.8; with 0.12.0's and 0.13.0's merged in). The
  loop asks nothing of a card that isn't one to ask: held for the guard's
  restart (`cardHeld`); out of the slot, none answering or another in it
  (`sectordisk::cardOut()`, what the player's card hold goes by); or
  refusing every write until a restart (writes off). The plays wait, 32 at
  most, and the boot's scan too, until the guard's remount
  (`remounted()`) or the end's `flush()`. Each ask of a card that is out
  is a mount tried, a second or two of the SD driver's tries with the loop
  held (the hold keeps its own tries on the decoder's task, 7 in its 2
  minutes), a scan there asked ten opens in one pass, and a slot's
  `f_stat` came to "the file isn't there", the play lost for a card that
  was back a moment later. The play log being the first to ask a card
  just pulled (nothing else read it since) no longer loses that play
  either: the next bullet.
- **A play the card fails is tried again** (`playlog::Outbox`; the
  review's FP1: any card error popped the waiting play for good, though
  2.20.3 names "the card pulled" as an outcome to log). The played
  file's `f_stat` says whose word its "no" is (`CardFat`'s `statFile()`:
  `FR_NO_FILE`, `FR_NO_PATH`: `the file isn't there`, no slot, as
  before; anything else, the card failed the read), and the journal's
  append says `Failed` for every card fault (a question of the log's
  files, a write, a sync, a rename). On either the play stays first in
  line: `[plays] seq 12 not written yet (the card refused it; 31.0 ms):
  tried again in 5 s or when the card mounts again, the same slot (try 1
  of 3); the plays behind it wait`. It is tried 5 s later
  (`Outbox::kRetryMs`) or at the guard's remount, three tries in all
  (`kTries`), then lost, and said so (`NOT written: the card failed it 3
  times ... the play is lost`). **The same slot each time**
  (`Journal::again()`): the seq NVS took at the first try and the bytes
  encoded then, so a play is never two slots that differ, whatever the
  clock did between the tries, and no second seq is drawn. A first try
  whose write landed, only its sync or its close failing, is found as
  the log's last slot (the drop note written with it, the slot before)
  and written over itself there, with the sync it was owed: one slot. A
  read the card fails on the way there says nothing, and nothing is
  written at that try. **Nothing behind it is written meanwhile**: the
  log's order stays the plays', and a card that is failing isn't asked
  again for each play in the ring. NVS refusing the seq, a blocked log
  (no twin name free) and no log lose the play at once, as before:
  another try changes nothing there.
- **A rotation tried again** ends as one the card never failed (the
  host test compares the cards byte for byte). Its step 1's count is
  owed a drop note from the moment `plays.1.jnl` is gone
  (`Journal::owedDrops()`), and goes before whichever slot lands next,
  the same play's at its next try or, that play lost, the next one's
  (before, a failed step 2 or 3 lost the play and the note). A rename
  the card fails at step 2 may have left both names on one chain: the
  cut-rename rule runs again before the next slot, as at a mount. **A
  `plays.1.jnl` that can't be read** for step 1's count (the review's
  FP3: one bad sector there wedged the log for good once `plays.jnl` was
  full, every later play paying the 524 KB read and lost): a read that
  fails leaves everything as it was, since the next try may read it;
  at the third rotation in a row that fails there
  (`Journal::kUnreadTries`, with the three tries the third try of one
  play) the file goes all the same, the note counting what was read
  before the fault: `[plays] the rotation couldn't read plays.1.jnl
  whole in 3 tries ...: it goes all the same, so the log goes on`.
- **A question the card fails answers nothing** (3.2.2's rule for the
  boot's files and 2.12.6's for the cut-rename rule, `tagstore::Fs::entry()`).
  The journal asked `exists()` and `firstCluster()`, which on FatFs say
  "no" and 0 for a read that failed as for a file that isn't there. On
  such an answer the cut-rename rule could remove a twin whose chain
  `plays.1.jnl` still used, the trim or a rotation remove `plays.1.jnl`
  under a twin, and an append whose open failed take `plays.jnl` for
  missing and make a new one over it (`FA_CREATE_ALWAYS`: every play not
  yet sent gone); each needs the fault at that very call, the first three
  a cut rename's twins on the card as well. Now every such question is
  `entry()`'s, and the first the card fails ends what was being done with
  nothing removed, renamed or made: the rule is left unsettled
  (`Journal::unanswered()`: no slot until a `settle()` is answered, each
  try of a slot asking again first, the play it can't place kept for
  its next try),
  a file the trim can't place stays for the next boot, a rotation fails
  with the log as it was (and is tried again with its slot), and no new
  `plays.jnl` is made unless the card says there is none.
- **Power-offs and restarts.** `PlayHistory::flush()` ends the open play
  (stopped), finishes the scan and writes every play waiting, gate or
  not: before the idle power-off's `powerOff()` (after its last look at
  USB power), before the CPU speed's restart, and in `restartNow()` (the
  card guard's restarts, "Try again", the format's, the console's `Bf` and
  forget), after the card worker's step. The settings the taps queued
  (`app/NvsLater`) are written first (`lib/core/OrderlyEnd`): this is the
  card, which can take long when it has gone bad, and that costs
  the plays alone. **And not the end** (`Outbox::flush()`; the review's
  FP6: no deadline, so a restart could hang on a dying card for the
  scan and every play's timeouts): each play waiting is tried once, in
  order, one in its 5 s wait too, and the flush is over at the first the
  card fails (the plays behind it wouldn't fare better, and each ask of
  a card that is going is the SD driver's second or two) and at 3 s
  (`PlayHistory::kFlushBudgetMs`, looked at between a scan's pieces and
  between plays: a healthy card's worst case, all 32 waiting at 15-20 ms
  each with a rotation's 524 KB read among them, is under 2 s,
  ESTIMATED). What is left is said: `[plays] before the restart: 2 of 5
  plays written in 512 ms; 3 NOT written: the card failed one, the rest
  weren't asked` (or `the flush's time ran out (a slow card)`, `the
  boot's scan wasn't done in the flush's time`). The haptic motor is
  stopped before the settings and the flush, not after
  (`endInOrder()`): a pattern under way doesn't run through them. Not to
  another card in the slot, nor to one whose
  writes are off (FatFs refuses every write: those plays are lost, and
  said so), nor with none in it: a card that was out is asked once (put
  back, that mount is a remount, the rule and the scan again), and out
  still, left alone (`NOT written (no card answers)`). `restartNow()` is
  also Rescan's restart and the guard's once its wait for the queue's
  flush is over (3.8). A hard power-off (PWR held, a flat battery) loses the open
  play and the ones waiting (2.20.5).
- **Costs (MEASURED on the host FatFs model**, `test_play_log`, a 32 GB
  FAT32 card with 16 KB clusters and the sector cache): 80 bytes of log a
  play; an append 2.14 card writes on average (one sector each: the
  data's and the directory entry's, a FAT sector when a cluster is
  added), at most 6, and 0.16 reads past the cache; the cap's worst case
  on the card 1,048,480 bytes (both files full), which the boot's scan
  reads whole (13,106 slots, about 660 card reads, 103 passes); a
  rotation reads `plays.1.jnl` once for its count (524,240 bytes, about
  230 card reads, on the loop in one go), once every 6,553 plays. NVS: one u32 write a play, one at each boot. The
  device's write time was ESTIMATED at 15-20 ms (below); MEASURED at
  14.8-16.6 ms in 0.14.0's checks (silent mode, the spare card).
- **Tests.** `test_play_log`: the slot and the drop note byte for byte;
  log.json's events (boots, plays, a host's `@time`, a sync's ACKS, an NVS
  erase) through the Journal give `plays/golden/` byte for byte and the
  reference's ops one for one; the vectors' boot rules, in scan pieces of
  1, 3 and 1,000 slots; a new epoch; NVS refusing the seq, the seq's last
  value; a cut append's tail written over; ACKS on the golden root and the
  four hardening files, and this board's rows kept first among 21 (other
  boards' before them: trimmed with them, kept without); the trim's ten
  cases; a rename the card refuses, tried again, and a blocked log going
  on after a disk check and a remount; a power cut at each of 28
  steps of appends and three rotations, three ways (CutFs): no chain freed
  that another name uses, every valid slot one the journal wrote, no seq
  twice, the log going on, the twins collected after a disk check; all
  nine twin names taken (blocked); an open the card fails, the question
  after it too, never a new log over one that is there; each question of
  the rule, the scan's opens, the trim and a rotation failed in its turn
  with twins on the card (`FlakyFs`: FatFs's answers), no chain freed that
  another name uses, the rule left unanswered holding the slots until it
  is answered (7 mutations of those, 6 caught; the seventh is a rotation
  that goes on past its first question, which the rename's refusal of an
  existing `plays.1.jnl` stops all the same); the drop note and what a rotation
  counts (a note read or not, no ACKS, saturating); the Tracker (a seek
  as long as the pause before it, paused or as it plays on: not played;
  a plain pause's audio either side counted); the
  WriteGate (a run of 33 tracks of 7 s: never open, 32 waiting, one
  lost); **a slot tried again** (`FaultFs`, a card that fails chosen
  calls over CutFs): the write refused, the write landed and its sync
  and close refused (unsynced: after the retry a power cut keeps it), its
  answer lost, the look for it failing, the open and its question, a
  remount between the tries: one slot each time, the first try's seq and
  bytes; the directory's write refused on FatFs itself (the slot once on
  the card after a mount); a rotation with each step failed in its turn
  (the question, the delete, the rename refused and cut between its two
  directory writes, the new file's open, its write, its sync) ending
  byte for byte as the one nothing failed, the note kept past a play
  given up on; a `plays.1.jnl` unreadable once (every slot counted) and
  for good (the third try goes on, counting what it read), its open
  refused; **the Outbox**: the `f_stat` failing once, the write refused
  once (a clock set between the tries doesn't date it again), the sync
  failing after the write, three failures of each kind (lost, the next
  play's seq the next), the queue's order kept, what is dropped at once
  (the file gone, NVS, blocked, no log), a remount ending the wait and
  the scan again before the boot's first slot, the flush (all 32 with a
  rotation, the first card failure, a play in its wait, the deadline on
  the plays and on the scan); 28 mutations of these, 28 caught; the
  card's commands; on the FatFs model, a cut append's tail
  written over (37 bytes across a sector's end, 79, 1) and a remount
  during the boot's scan (a file held open across it, the card out for
  the whole scan, a scan again with the same count, none after a slot);
  `history` in the vectors' `device.txt` texts. `test_playback`: the
  controller's word for every action, at joins, Repeat One, failures, the
  sleep timer's end of track, waits,
  edits, the fence, the card hold (its let-go, its tries, a seek into it,
  its end paused, a pause under it) and the firmware's `endPlay()`. `test_nvs_layout`
  (schema 6, `plays` and `clock`; the unit that ran this work's builds
  under schema 5), `test_card_contract` (`history=1`).
- **The device check** (V2, on the spare card, never the music card):
  1. Boot with the spare card: `[plays] the play log: epoch ... (new:
     NVS had none)`, then `[plays] ready: boot 1 of this epoch, the next
     seq 1`; `/.player/device.txt` ends `history=1`.
  2. Set the clock (`@time`, HOST-STATUS.md), then play three tracks
     through with gapless joins, skip a fourth after about 20 s, pause a
     fifth once and stop it: one `[plays] seq N: ...` line each, about 2 s
     into the next track, with its write time (expected 15-20 ms); the
     `[stats]` lines' `underruns=` unchanged throughout, on the speaker
     and on Bluetooth, and no click at the joins.
  3. The card in a computer: `python tools/playlog.py read
     .player/plays.jnl` lists seqs 1-5 with those outcomes, playedMs near
     what played, one pause on the fifth, startedAt the wall time; a
     sixth play made before `@time` (after a boot with the RTC unset)
     has startedAt 0 and clock 0.
  4. The orderly paths: on battery, pause mid-track and let the idle
     power-off run (`Is30`; on USB it stays on and writes nothing):
     `[plays] before the power-off: 1 play written`, and the play is in
     the log, stopped. The same through the CPU speed's restart, and
     through `Bf` (`restartNow()`; its next boot is a fresh unit for
     Bluetooth, the pairing kept). Tap a setting within a second before
     one of them (the Bluetooth power, then Restart on the CPU speed's
     dialog; or Pause, `Is1`): `[nvs] saved power/bt_tx` comes before the
     `[plays] before the ...` line, and the setting is there after the boot.
  5. Cuts: hold PWR mid-track (a hard off): the next boot's log has every
     play before it and not the open one, no damaged slot. Pull the card
     while a slot is due (right after a skip), put it back: the card
     guard's line, then the slot that waited and the next ones written
     (no `NOT written: the file isn't there` for the pull; or the
     restart's `NOT written` line for another card). If the slot was
     asked before the guard knew the card was out: `[plays] ... not
     written yet (...): tried again in 5 s or when the card mounts again,
     the same slot (try 1 of 3)`, then at the remount its `seq N: ...
     (written in ... ms, at its try 2)`, once in the log on a computer
     (`tools/playlog.py read`: no seq twice, none missing but a play
     said lost). Pull it during a
     track, pause when the next one holds (`[queue] the card is out`),
     put it back a minute later and press Play: no `[plays]` line while
     it was out, the loop's passes as short as before the pull (`ui`),
     and the cut track's slot about 2 s into the track that plays. After a boot, before any play
     ends, pull the card and put it back: `[plays] the card mounted again
     before this boot's first slot: the boot's scan begins again`, then
     the `ready` line again with `begun again after a remount` and the same
     boot number.
  6. NVS erased (the terminal's install with `--erase`): a new epoch at
     the next boot; the old slots stay; new plays' seqs from 1 under the
     new epoch.

### 3.11 As built (S1): the listening stats

docs/LISTENING-STATS.md's S1, the store (its 9.5: C4-C10), on
`claude/listening-stats-s1`: first built 2026-11-11, and reworked by that
plan's 5.14 (R1-R7, 2026-11-16) after its second device round. Every play
on the card, from every player that wrote its log, is counted from the
play log (2.20) into `/.player/stats.bin` and the base file it names,
`stats-<gen>.bin` (2.12.6's names; the format is that plan's 5.2-5.3,
which no software reads), nothing on the screen yet. Internal RAM holds
a fixed resident set of at most 2,048 B (HEAD, MARK's first 16 rows and up
to 40 records: the slots that count folded since the last save), and
PSRAM nothing of the stats between calls but the boot's scan's blocks
and, on a card past 8 MARK rows, MARK's block (since 2026-11-17: the
plan's 5.14, "Moved to internal RAM", and its internal-RAM review); the aggregate
is in `stats.bin` alone, and every save merges the records into it as it
streams. lib/core `StatsFold` (the fold: HEAD, MARK, the records and a
boot's overflow), `StatsFile` (the card's files: the read, the streaming
save, the compaction) and `StatsGlue` (the session's rules: the play
log's `playlog::Folds`) are portable and host-tested against
`tools/statsref.py`, the reference, and its fixtures and sessions
(`test/fixtures/card/stats`, made by card_fixtures.py: 2.17's item 10);
`app/ListeningStats`, a member of `app/PlayHistory`, is the firmware's
side. Built for `core2` and `core2-dio` with every guard. S1 as first
built ran on the Core2 in two device rounds (below). The rework's gate was
met on the host (2026-11-16, the plan's section 1, "The rework's gate"),
and its device re-run (2026-11-17, against main's figures in the same
sequence) matched main's PSRAM at every point but one: after a library
update made while a FLAC played, 106,484 B largest free against main's
188,404 B, the glue's 3.2 KB object having moved Auto DJ's kept block out
of its hole. By the owner's decision ("Move it") the resident set is in
internal RAM since; **that build is host-gated, flashed and
device-checked** (2026-11-17, the spare card, main's firmware beside it
in the same sequences; the plan's 5.14, "Its device re-run"): on the
speaker its PSRAM equalled main's to the byte at all 46 `D` and
`[dj] joined` lines (those runs' folds ended before the first frame),
and its internal RAM read 2,180-2,192 B under main's at the boots'
lines from the library's load on (the build's 2,096 B of `.dram0.bss`
and about 90 B more); with the headphones linked first and a real
A2DP stream, OPUS.md's G5 held on both firmwares, steady `ram=` 56K on the
move (58K on main) against 50K and the session's lowest 49,124 B
(51,000 B) against 42 KB. On the same build B1 (2026-11-17) found the
largest free block split for the session where the first frame or a
queue came inside the boot's hold: 589,812 B against 638,964 B at the
join, 442,356 B after a full-log boot. The plan's fix A + G and the
room's trigger (5.14's "The hold's T") close it, device-checked
2026-11-18: every take Closed, the join's largest and `D` main's to the
byte, but for one after-stop `D` that the card's boot walk split as it
splits main's (the plan's C3/M3). On 2026-11-19 (the plan's section 1
and 5.14, "Its device runs"): the head with main's #62 (6e09a55) passed
E (the boot's save before the trim, M-full's slots folded) and K (each
rotation's save before its delete) and equalled main 89188f4's `D`
(C3h/M3h); with main 987216f merged in (985f4a9: #63's hole hint, #64's
waits and its 4,095 B malloc limit, which puts each File's 4 KB stdio
buffer in PSRAM) PSRAM equalled main 987216f's to the byte at every
compared `D` and join, a track's buffer opened inside the hold among
them (C4/M4, visit A), and a failed save on a card with one free
cluster took 98-191 ms a try (visit B), about 5.3 s before #63. In G5's
play-before-link order (OPUS.md 2.1) main 89188f4 itself read 35,916 B,
under the session floor; on the merged build silent mode read 42,808 B
(200 B under 42 KB; main 987216f 45,140 B) and a real stream 50,764 B
(7,756 B over; main 52,872 B). By the owner's call (2026-11-19) the
session floor counts the real stream's figure, silent mode's recorded
beside it. `device.txt` gains no key: the
transfer never reads the stats (2.11). What the code decided where
the plan left room (the plan's text amended in the same commits; its
section 1 and 5.14's "As built" notes list the changes):

- **The play log's hooks** (`lib/core/PlayLog`). `Journal::Config::folds`,
  null by default: the scan, the trim and the rotation as 0.14.0's
  (test_play_log's 33 earlier cases pass without it). With folds the boot's scan always reads (no new
  epoch's shortcut). Every log file is opened with `openRead()`, with or
  without folds (the same file, the same card commands), and an open the
  card failed or a read that failed is a file not read whole
  (`Booted::partial`, `Folds::partial()`). Without folds a damaged file
  still reads as missing; with folds an open that finds nothing, the card
  not at fault, is asked `look()`, and Unknown (FatFs's FR_INT_ERR: the
  records on the way to it damaged, the file perhaps there) is a file not
  read whole too (the S1 review: a MARK saved past it would lose its
  plays once a disk check makes it readable). Each slot `decode()` says Ok goes to `slot()`, after the
  damaged-slot skip. `finishScan()` asks `save(Boot)` after the boot
  count and before the trim (and on the path where the boot count's NVS
  write fails), never after a partial scan; the trim then takes a file
  only when that save landed, or when the card's MARK covered every play
  in it during the scan (`covered()`). `rotate()` asks `save(Rotation)`
  after its count of `plays.1.jnl` and before the file is deleted or
  renamed to a twin, when it holds a play the card's MARK doesn't cover
  (or, after a whole scan, couldn't be read whole by the third try that
  goes on); the answer is ignored: the log never waits on the stats.
  `Outbox::Env::written()` (empty by default) comes after `tried()` and
  before `pop()`, for a written slot only, with the encoded slot.
- **The seq rule** (its own commit, f45fb48, which the owner kept on
  2026-11-18): 2.20.4's "At boot" sentence as written, the next seq
  max(NVS's, the log's, ACKS's, MARK's) + 1, ACKS's for every build,
  MARK's with the stats; `tools/playlog.py`'s `boot_seq()` and the
  vectors' sixth `atBoot` case (NVS behind ACKS) with it. Dropping it
  would undo those, and two of the stats' sessions (`nvs-back`,
  `log-deleted`) would lose plays.
- **The resident set** (the plan's 5.14, "Moved to internal RAM",
  2026-11-17). One object, the glue's (`statsglue::Glue`: the fold's HEAD,
  MARK's first 16 rows of 28 B and the 40 records of 20 B, the store's
  copy of the card's header, the last read's and the last save's reports,
  Hm's 4 log keys, the counters), in internal DRAM's `.bss`
  (app/ListeningStats' `s_glue`, made with placement new in
  `PlayHistory::begin()`, never destroyed; not an internal-heap carve, so
  it never splits a free block another internal carve would take and
  can't fail, though it shrinks the DRAM heap above `.bss` by its size,
  which can move a carve to the next internal heap): 2,008 B on the
  device since the PSRAM fix (`xtensa-esp32-elf-g++`'s `sizeof`; 1,992 B
  as moved), under a `static_assert` of 2,048 B, internal RAM's margin
  (the plan's 11, counted as the build's `.dram0.bss` over main's, 2,344 B
  over S0's since the PSRAM fix, the hold's 232 B among it; 2,096 B as
  moved: from the lowest figures
  then held with the headphones linked, 3.8's of 2026-11-04, G5's steady
  50 KB was expected to hold with 0-1 KB to spare, a walk on the card
  worker 364 B over 42 KB, and a whole Rescan's scan under a Bluetooth
  play, 43 KB then, to come under 42 KB). Hence 40
  records, not the design's 96, and their save each 24 plays, not 64;
  `tools/statsref.py`'s `RECORDS` and `SAVE_AT` and its sessions with them.
  Measured with a link on 2026-11-17 (MEASURED, the move's re-run, main's
  firmware beside it in the same sequence): steady `ram=` 56K (main 58K),
  the walk's lowest 49,288 B (51,304 B), the Rescan's 49,124 B (51,000 B),
  so both floors hold with about 6 KB to spare, on main too (the link
  first, a real stream). That is
  5,169-7,215 B over what was expected: main itself now reads about 6 KB
  over 3.8's figures (the Rescan here a whole re-read of 19,417 records,
  976-1,002 s, where 3.8's took 52 s), and the move costs 1,860-2,192 B
  against main at every figure read to the byte but one sampled (2,320 B).
  In G5's play-before-link order (OPUS.md 2.1; MEASURED 2026-11-19):
  main 89188f4 35,916 B since the boot (g5h-main1b), main 987216f
  45,140 B in silent mode and 52,872 B on a real stream, the merged build
  (985f4a9) 42,808 B and 50,764 B: S1 2,108-2,332 B under main, about its
  `.bss`. The owner's call (2026-11-19): the session floor counts the real
  stream's figure, silent mode's, 200 B under, recorded beside it.
  Before it (the rework as first built) the object was a 3,200 B PSRAM
  block under a 3,584 B budget. A card with more than 8 MARK rows (each
  player or NVS erase adds one) gets one block more at the boot's read,
  its rows and 8 more (`statsglue::Memory::keep`: plain `psramAlloc`
  since the plan's fix G; at the top of PSRAM's largest free block
  through `topAlloc()` before it), kept for the session; internal RAM holds the object alone whatever the
  card (the plan's internal-RAM review: on the internal heap the block's
  size, the card's, had no bound and no place in the budget). Nothing else is held between saves: HOUR, DAYS, RCNT and TRKD
  are read from the card at each save, no library update asks anything of
  the stats, and every PSRAM block they carve is given back in its call
  (a read's, save's or look's work memory, its FatFiles and FILINFOs) or
  by the boot's scan's end (the ranges' block; a full log's overflow once
  its save lands or after its last try).
- **The read** (the plan's 5.4), in `PlayHistory::begin()` before the
  journal's `begin()`: `stats.bin` read whole in one pass, every section's
  CRC and order checked as it streams (the CRCs judged first, then a HEAD
  under 128 B, then the rows' order, as the reference reads), HEAD and
  MARK loaded into the fold, the other sections checked and not kept. A
  card fault (Io) is read again after 100, 300 and 1,000 ms through a wait
  hook (`delay()`); damaged records once. A corrupt `stats.bin` is read
  twice, then renamed `stats.bad` (an older one removed first), which never
  shares a cluster chain: with another entry on `stats.bin`'s chain,
  `stats.bin` goes to a twin instead. The base is read whole (the
  reference's `load()`: its rows' CRC, order and count, no row kept; 24 B
  a played track) and is lost only when the card says it isn't there or
  its header's CRC is another file's; any other failure is Unread, the
  stats off this session. Its neighbours go once it checks whole.
  `StatsCheck`, `settle()`'s check of a lone tmp, answers Unknown (the tmp
  kept: it may be the only copy) for damaged records too. A remount drops
  the folds at once (`scanBegan(true)`); its read, once and with no waits,
  runs at the scan's first piece, in a pass the write gate lets through,
  where Auto DJ's join isn't Working and no library update is asked, never
  in the card guard's step; it carves nothing, so a MARK with more rows
  than the object and its block hold (another player wrote the card while
  it was out) is a read with no memory: the stats off for the session,
  never a MARK cut short; a corrupt file is left for the next boot
  (Unread, never renamed on one read); none while the orderly end
  flushes, or when the flush starts before it ran (the folds dropped,
  nothing saved). No read after a library update.
- **The fold** (5.6, 5.14). Each slot that counts, above the card's MARK,
  is a record: its path hash, its time in seconds from 2026 (0 undated),
  its playedMs, a play, a skip or neither, its source, boot or live (its
  round). The boot's fold carves, at the scan's first piece, its ranges'
  block at the top of PSRAM's largest free block (through Auto DJ's
  spacers, 64 KB kept free with the block carved, the free block they
  leave above it closed by caps until the fold's end: the plan's 5.14,
  fix A): per MARK row the seq range each log file gave
  (80 B, at most 10 files), and the root's ACKS rows above MARK (112 B
  each, at most 16) for the gap; 1,284 B for 16 MARK rows and no ACKS row
  above them, 3,076 B at most (4 B over and aligned to 8: the ACKS rows
  hold a u64, and PSRAM's heap gives 4-byte-aligned blocks), given back at
  the fold's end. Each slot once and the gap as first built. Past 40
  records the boot's fold goes on in overflow chunks of 16,384 B (819
  records), at most 16 (a full never-synced log, 13,106 slots), in one
  arena of 262,080 B carved at the top too at the first chunk (fix A;
  chunk by chunk when PSRAM has no block for it), carved by the fold at
  the record that needs one (the scan's pieces reserve no look-ahead, `statsglue::kReserveAhead`
  0: R6 had found the first piece's reserve of 128 slots carving one at
  every boot, which the rework review took out), so only a fold past the
  40 records holds chunks, a full log's, once a card. A card that goes
  away during the scan (out of the slot, or writes off), which stops the
  scan until a remount, ends the fold at once as a partial scan's, its
  blocks given back (`Glue::scanAway()`).
  Chunks no record needs are given back at the fold's end; a partial
  scan's overflow, or a fold out of memory's, is dropped there, and the
  session is behind its log (below); a fold out of memory within 40
  records keeps them, never saved. A play written is folded live into the
  records (while a boot's overflow waits for its save, into its last
  chunk's room); the 41st, with the records full after a save that didn't
  land, isn't folded, and the session is behind. Each save sorts the
  records in place for each section's key (a heap sort: `std::sort`'s
  introsort recursed on the loop's stack).
- **The saves** (5.5, 5.14): the boot's, inside `finishScan()` (the only
  one that may compact, and only at the update step's safe point: nothing
  playing, or the heard track 20 s or more from its end and no seek in
  the last 2 s, never with a restart asked or a play waiting); the
  records' (new): due once the records number 24, however they came, at
  the first pass the write gate lets through, before that pass's slot, so
  it holds exactly the records taken by then; it waits while the card is
  away and behind a library update's fence until the records reach 40,
  then runs whatever the fence; refused in the orderly end's flush; one
  that didn't land is due again once the records pass the count it was
  tried at; a rotation's; and the console's `Hs`. A boot overflow's save
  that didn't land (a step the card failed, no work memory, the card
  away) is tried again at later passes 100, 300 and 1,000 ms apart, four
  tries in all, the overflow held meanwhile; after the fourth, a refusal,
  or the end's flush, the session is behind and the chunks go. The glue
  refuses first, in this order: the stats off, or the folds dropped; the
  boot's and the records' while the orderly end flushes (the flag set as
  `PlayHistory::flush()` starts, before its remount); a rotation's in that
  flush with under 1 s of its 3 s left; the card away (out of the slot,
  writes off, another card); a log file not read whole this session;
  behind (`Refused::Behind`: the session lacks slots the log holds above
  the card's MARK). `Hs`: the library update's fence, the stats off, the
  boot's scan or its overflow's tries, a partial scan, behind, the card
  away. Then the store: a tmp an earlier save holds is promoted first, in
  a call of its own before the save's work memory is carved (`promote()`:
  promoted, the card's MARK then the held copy's; lost or no longer ours,
  behind; another copy there, changed); `settle()`; `stats.bin`'s header
  on the card against the one this RAM stands on (a change refuses this
  save and every later one this session). Then the merge, nothing of the
  card's rows kept: a counting pass reads `stats.bin`'s HEAD to TRKD, each
  section's CRC taken as it streams, merged with the records by ⊕ (the
  plan's 5.2), counting the rows each keeps after its cut (HOUR's newest
  840, DAYS' newest 400, RCNT's 32 days and then 4,096 rows by whole days,
  merged a second time when its count passes 4,096); a compaction when due
  on the merged TRKD count (the base, the card's TRKD and the records,
  three sorted streams, into `stats-<gen+1>.bin`, written with
  `FA_CREATE_ALWAYS` and its size checked, never under the name
  `stats.bin` names, its 72 B frame written last by hand; a read the card
  fails in it, or rows failing their CRC or order, is a compaction failed,
  and the save goes on uncompacted); a writing pass, HEAD and MARK from
  RAM and the four sections merged again, through `ContainerWriter` into
  `stats.tmp` in pieces ending on the file's 4 KB boundaries (a section
  whose merge gives another count than the first pass is a save failed,
  step "rows"); its size checked, then `replace()`. Landed: the records
  emptied, the overflow given back, the card's MARK the one written. Held
  (`replace()` false, the tmp whole): the tmp holds every record, so the
  records are emptied, the overflow given back and HEAD is the plan's, but
  the card's MARK (what `covered()` answers by) stays the one before until
  the promotion. A section whose CRC fails under the header RAM stands on
  (`Saved::Damaged`: the card's copy damaged under the session): behind at
  once, `H` naming the section; the next boot reads it Corrupt. A read the
  card fails in either pass is a save failed, tried again. No free space
  is asked for first: on a card with one free cluster `stats.tmp`'s
  allocation fails, and FatFs's search for its clusters held the loop
  about 5.3 s a try after the first on the device before #63 (B2), and
  98-191 ms a try with #63's hole hint (visit B: Costs, below).
  Nothing new since the card's copy: nothing written. The work memory
  (`statsfile::kWorkBytes`: the writer, its plan, two containers, two row
  readers, the cursor, the merge's rows, a 4 KB buffer and two of 2 KB)
  is 11,456 B on the device (11,488 B on the host), carved in PSRAM for
  each read and save and given back, beside a 4,148 B FatFile for each
  file open (`FatFs::open()`'s): 19,752 B in three blocks for a save,
  23,900 B in four for a compaction.
- **The trim** (2.20.2): a file goes when ACKS acknowledges it and every
  play slot in it is at or under the card's MARK (the save's, or the
  boot's after a save that failed or was refused). With the stats off
  (unread, a newer major, no memory) the glue is still the journal's
  `Folds` and covers nothing: nothing is trimmed, and the rotation alone
  bounds the log. With no PSRAM for the glue the journal has none:
  0.14.0's trim.
- **The loop** (`PlayHistory::loop()`): the stats' look at every pass
  (the safe point, the seeks counted there, Auto DJ's join, a library
  update asked); before each piece of the boot's scan (128 slots) its room
  taken, so the piece carves nothing; the scan waits that pass while the
  join is Working, and, before its first piece, while an update is asked.
  After the scan, one thing of the card's at a pass the write gate lets
  through (`statsglue::turnOf()`): a stats save due first (the boot
  overflow's next try, the records' save), else one play's slot, else
  `Hs` once no slot is due that the card may take (S1's device round 1:
  `Hs` at the pass the gate opened had saved "nothing new" with 4 plays
  waiting). `Hs` is refused at once during the boot's scan, else queued.
  While the scan holds its blocks (the ranges' block, the overflow) an
  update asked waits in Asked (`LibraryUpdate::Wait::Stats`, its scan line
  "the listening stats' boot scan (its blocks)") and Auto DJ's join
  doesn't begin (`AutoDj::Env::statsHold`); never both waiting. While
  overflow chunks are held (a full log's fold, once a card) a track's
  start waits (main.cpp's `OutputHold` for a start not from Playing;
  lib/core PlayGate's `In::statsHold` decides the rest, host-tested: a
  wait for the headphones begins as ever and is released only after the
  hold, with its "Now playing on"; one on the speaker or with them
  connected is the stats' alone, `[play] the start waits for the
  listening stats ...` then `... gave their overflow back: playing`;
  nothing is released, given up or cancelled meanwhile but by the
  listener). Now Playing's "Waiting for SPYDRONE" strip, its [Play on
  speaker] and [Cancel], and the "Waiting for" toasts show only for a
  wait for the headphones (`AppState::headphonesWait()`); the stats'
  moment shows the play button's spinner. The memory check's
  hook is Auto DJ's alone again (since the Library's search: the search's
  block first, then Auto DJ's join, 3.4.2); the stats add nothing to an
  update's fence or its `alsoFreed`.
- **The root's commitTime** is kept in `cardroot::Root` (0 without a
  root): sinceDay's last fallback; a save's `hasCommit` is a commitTime
  that isn't 0. `tools/synthtransfer.py --acks DEV:EPOCH:SEQ[,...]` writes
  a root with ACKS rows (2.5.6), for the trim's device checks.
- **Lines and console.** `[listen]`: the read (the boot's, a remount's:
  generation, bytes, the base, MARK's rows and its block), each save
  (`saved (boot|records|rotation, before plays.1.jnl leaves the log|Hs):
  stats.bin generation N, B bytes (TRKD n rows, RCNT n), in M ms ...` or
  `NOT saved (...): why`; the boot's before `[plays] ready ... trimmed`; a
  try past the first `boot, its try n of 4`), the overflow held or given
  back, a log file not read whole, the card gone away during the boot's
  scan (the fold ended as a partial scan's), the boot's fold at the scan's end
  (slots, met twice, the gap, passes, the scan's ms on the loop, the
  ranges' block, the overflow at its peak, the records, MARK's rows, and
  why no save if none), one line each. The console's `H` (the state, the
  card's header and each section's rows read now, HEAD, counting since,
  RAM: the object, the records, MARK's rows and room, the overflow and the
  ranges' block; the last save, and for one with nothing new the
  generation of the card's `stats.bin` that holds it all, where round 1
  printed "0 bytes, generation 0"), `Hd` (`stats.bin`'s DAYS and HOUR
  merged with the records), `Hm`, `Ht<16 hex>` (the base's row ⊕
  `stats.bin`'s TRKD ⊕ the records) and `Hs` (README; the plan's 9.3): each
  look carves the work memory for its call, and since the plan's
  internal-RAM review waits for it as `Hs` does, at a pass the write gate
  lets through and not behind the library update's fence (`H`'s RAM part
  and `Hm` print at once).
- **Costs** (MEASURED-HOST: the core2 build and its link map, the host
  tests; the resident set in internal RAM, 2026-11-17). Flash 4,466,803 B
  (core2-dio 4,466,835 B; the tree before its commit, its version string
  6 B longer than a clean one's), 43,112 B over S0's 4,423,691 B (the
  rework's gate 4,466,739 B; S1 as first built's last 4,474,431 B at
  414488c). RAM 61,152 B (`.dram0.data` 25,112 B, `.dram0.bss` 36,040 B):
  the glue's object (1,992 B) and 96 B of statics over S0 (the rework
  with its object in PSRAM: 59,160 B); 61,160 B since the plan's
  internal-RAM review (`Ht`'s hash, 8 B: the console's looks wait for a
  pass; core2 flash 4,467,151 B, the tree before its commits); 61,408 B
  since the PSRAM fix and its review (`.dram0.bss` 36,296 B: the object
  2,008 B, the hold's lines and state 232 B; the DRAM heap 79,040 B).
  Flash 4,472,587 B since the PSRAM fix and the room's trigger (d4a5357;
  core2-dio 4,472,619 B), 48,896 B over S0's. At 9a0532c, main's #62
  taken in: flash 4,475,447 B (core2-dio 4,475,479 B), RAM 61,424 B
  (`.dram0.bss` 36,312 B), IRAM left 5,157 B. Read against main
  89188f4's build (flash 4,426,627 B, RAM 59,080 B, IRAM left 5,161 B:
  the plan's 11), not S0's, which would count #62's code as the stats':
  48,820 B of flash, 2,344 B of RAM (all `.bss`), IRAM 4 B under. At
  985f4a9, main 987216f merged (#63, #64): flash 4,478,003 B (core2-dio
  4,478,035 B), RAM 61,464 B (`.dram0.bss` 36,352 B), IRAM left 5,157 B;
  against main 987216f's CI build (flash 4,428,759 B, RAM 59,120 B, IRAM
  left 5,161 B: the plan's 11), 49,244 B of flash, 2,344 B of RAM (all
  `.bss`), IRAM 4 B under. `iram_diet: 51 of 51`,
  `cache_guard` and `flash_guard` ok. IRAM left 5,157 B with S0's 25
  `libc_a-*` objects in `.iram0.text` and no IRAM attribute: one
  `libphy.a(phy_chip_v7_cal.o)` literal, merged or not as libphy's COMMON
  symbols move in `.dram0.bss` (the plan's 9.5, C9's "As built"), is the
  4 B between it and S0's 5,161 B, which the rework at R5 had. The loop's
  stack (`-fstack-usage` sums, FatFs's own frames not counted): the
  records' save 1,488 B deep from `PlayHistory::loop` (its sort 1,136 B,
  its merge's read 1,056 B), a boot overflow's try the same, a rotation's
  save 2,464 B (the deepest: under the rotation's own deepest, its `onOp`
  printf, about 2,592 B), 2,736 B in the end's flush, the boot's save
  1,696 B, `Hs` 1,456 B, a remount's read 1,568 B, the console's looks
  in `Hs`'s turn since the internal-RAM review (`Hd`'s open 1,296 B, its
  line about 2,096 B with printf's own; `Ht`'s open 1,248 B); the save's `[listen]`
  lines with printf's own (about 1,392 B): the records' 2,000 B and the
  boot's 2,208 B before `_dtoa_r`'s callees, a rotation's owed to the next
  pass (`ListeningStats::owedLine()`, 1,856 B), never under its save (the
  rework review: under it, about 2,976 B, it had been the deepest)
  (ARCHITECTURE.md, "The loop task's stack"). A full log's
  `stats.bin` is 133,616 B in 37 writes, 30 of them whole 4 KB pieces;
  its next save, compacting it, reads 270,420 B of the card; its overflow
  262,144 B in 16 chunks, the heap's peak with the boot save's work
  memory 273,632 B on the host (S1 as first built's fold peaked at 396,744
  B); the scan, the fold and the save about 3.85 µs a slot on this PC.
  Those are host figures, as are the flash, RAM and IRAM above. On the
  device (the plan's 5.14, "Its device runs" and "Its device re-run";
  the spare card): a full log's boot save, 143,672-143,872 B for
  3,518-3,519 tracks, in 2,487-2,689 ms; its overflow in the arena,
  262,080 B (262,144 B carved) and 81,276 B of caps; the scan's 103
  passes 3,678-4,040 ms on the loop with that save (about 1.2-1.4 s
  without); a start asked meanwhile waiting 4.39-4.75 s; the next boot's
  compaction 1,336-1,442 ms (a 19,074-19,079-row base, 457,848-457,968
  B), the upper ends visit A's (s1mv-a1, s1mv-a2); the records' saves
  91 ms (a 16 KB `stats.bin`), 225 ms (60,688 B) and 502 ms (144,544 B);
  `Hs` under an MP3 143 ms; the loop's stack's lowest since the boot
  3,508-3,708 B across them, a bound, and 3,708 B at every stop of K's
  two rotation saves (b3h-kcap, 2026-11-19).
  On a card with one free cluster (B2, d4a5357, before #63) each failed
  save after the first held the loop 5,295-5,398 ms (the boot's 5,430 ms):
  FatFs's search for `stats.tmp`'s clusters reads the whole FAT, and the
  store checks no free space first. With #63's hole hint (3.2.4; in S1
  since 985f4a9) the same card and stops took 98-191 ms a try (visit B,
  2026-11-19), and the boot's save, the first allocation after a computer
  filled the card, 5,523 ms once (#63's uncovered case, main's too); a
  few free clusters far apart and a free count not known stay uncured, by
  code. A save doesn't check free space first (the owner's call, settled
  2026-11-19 with the other eight: the plan's section 1).
- **The heap model** (the plan's 6.7 and 5.14, MODELLED: test_autodj_join,
  the firmware's own glue on a card in memory, every PSRAM block it carves
  through the model heap; nothing resident there since the object is
  internal RAM's, but MARK's block on a card past 8 rows, at the top
  from the internal-RAM review to fix G, where the heap puts it since;
  the plan's 5.14, "The hold's T": the hold's cases Y1-Y7, main's line
  with fix A). S1 as first
  built held 62-195 KB in PSRAM and gave it back at each library update's
  fence; the two-update model passed, but S1's device round 2 (below) found
  the blocks carved again after each update moved the decoders'
  long-lived blocks, and the multi-update model
  (`test_the_listening_stats_across_updates`: 5 updates, the decoders'
  carves as the device asks for them, a `Dc` after each or not, joined per
  step against main's run in the same history) failed it at 47 of 360
  steps. The rework fails none of its 65 named steps nor of the 360 with
  the device's decoder requests (2 of 360 with the old shapes, both the
  control's: main with its queue block 2,048 B longer), in each of ten
  ways (a usual boot or a full log, the scan or the join first, a records'
  save at 40 in a fence, a boot save failing all four tries, the scan
  after an update, the root's ACKS 16 rows above MARK: the ranges' block
  at its largest, 3,076 B), its boot's join main's (main's with the Opus
  first where a start asked during a scan that comes first opens it
  before the join, as the firmware orders it: the rework review). Since
  the object left PSRAM, wherever no stats block is live when a decoder
  opens the rework's figures are main's to the byte (a full log's ways),
  and the old decoder shapes' boot's join is main's too (it was one class
  under with the 3,584 B block); a usual boot's start opens the Opus under
  the ranges' block and a few later steps differ within main's own
  variation. Its waits are load-bearing (a full log's overflow held
  through the first update's build fails 15 of 65 steps, carved in its
  fence 1, and a start let through under a full log's overflow beside a
  3,076 B ranges' block costs the boot's join 65,536 B, with the device's
  decoders). `test_the_listening_stats_in_a_model_heap`'s 13 shapes (P =
  2,214 and 19,478, 300 slots and a full log, saves landing or not, 12
  players' MARK rows) all join the control's 360,436 B. The model doesn't
  reproduce round 2 on round 2's own sequence: the device re-run against
  main's figures decides. It has since: the move's re-run gave main's
  PSRAM to the byte in its sequence, B1 found the move's hold splitting
  the largest free block in others (a sequence the model didn't have),
  and fix A + G's runs gave main's figures again (below); L, Lq and Lo2
  after such a boot are not run.
- **Tests.** `test_stats_fold` (19 cases: the records merged with every
  fixture's `stats.bin` through the cursors byte for byte, random sessions
  against a plain-map model, the 24/39/40 edges, MARK's room, the
  overflow, a fold out of memory), `test_stats_file` (19: the read's
  verdicts, every save and base byte for byte, a cut at every write step
  three ways, a failure at every question, the three streams, a damaged
  section, 34 of the 36 sessions through the store), `test_stats_store`
  (23 since fix A, every session through the hold's `TopHold` too: the
  real journal, tracker and outbox through the real glue over
  CutFs, FlakyFs and FaultFs, every boot of `stats/index.json` and all 36
  sessions of `stats/sessions.json`, 290 steps, compared byte for byte
  after each; cuts, faults, remounts, partial scans, two players, a 0.14.0
  boot, the full log, the saves at the gate, a cut at every step of a
  records' save, the overflow's tries, MARK's room (its block through
  `Memory::keep` alone) and a remount past it,
  the scan and a library update, the card away mid-scan),
  `test_library_update` (39: the update waiting for the stats' scan),
  `test_play_gate` (32: main's 24, #62's 1, and the start the stats
  hold, 7), `test_autodj_join` (45: the two cases above, and fix A's
  hold, its caps and a decoder's room, Y1-Y7 and U1-U11 and U13-U16),
  `test_play_log` (42: the 33, the boot rules' sixth case, 8 for the
  hooks, 1 for the seq rule),
  `test_card_root` (34: commitTime); `tools/test_statsref.py` (64),
  `tools/test_playlog.py` (32), `tools/test_synthtransfer.py` (63:
  `--acks`); card_fixtures.py's 671 files. The whole native suite: 111
  suites, 2,384 cases, all passing at d4a5357 (the room's trigger's gate;
  the move to internal RAM: 2,366; the rework review's fixes: 2,366; R6:
  2,358); at 9a0532c, main's #62 taken in, 2,389 of 2,389 (#62's 5
  more); at 985f4a9, main 987216f taken in, 113 suites, 2,423 of 2,423
  (main 987216f's CI: 2,325). Mutation checks of the rework: the reference 15 of 15 caught,
  the fold 23 of 23, the store 23 of 24 and the glue 19 of 20 (the two
  missed equivalent).
- **The device check** is the plan's 9.5 table (runs A-L on the spare card
  rebuilt with synthcard, synthtransfer and `statsref.py seed`) for S1 as
  first built, and 5.14's re-run for the rework. **Round 1** (2026-11-12
  UTC, the owner's Core2 with the spare card, silent mode, S1 at 0164e8a;
  no control run): A-D and J passed (the seed folded once, B's plays,
  skips and time, the reset's fold and save then nothing more, the
  read-back, the tmp's size check with the sector cache verifying). H, K
  and L passed in part: `Hs` at the pass the gate opened saved "nothing
  new" with 4 plays waiting for that gate (fixed since: the plays first);
  K's boot save left 3,700 B of the loop's stack unused (over the house's
  2,548 B), G's rotation saves not run, and the DO-low half can't be run
  (3.8's fault switch isn't in this firmware); L's give-backs and re-reads
  ran (16-18 s given back, re-reads of 40-86 ms), two fences' plays went
  into the give-back's ring (fixed since, then gone with the give-back).
  The `[ui] slow pass` lines (about 38 ms each, hundreds in A, C, D and K)
  came on an empty lit Now Playing, not from S1's code. **Round 2**
  (2026-11-12, S1 at 414488c and main at 218822a as its control, one
  script, the same board and card): PSRAM's largest free block after an
  Opus update was 188,404 B against main's 294,900 B (under Auto DJ's
  245,764 B line where main is over it), and 57,344 B under main's from
  the boot's join; the stats' resident blocks, carved again by good fit
  after each update, moved where the decoders' long-lived blocks landed.
  The owner chose the rework. **The rework's re-run** (2026-11-17: boot 2,
  run H and L parts, Lo and Lo2 with `D` and `Dc` after each update,
  against main's figures in the same sequence) matched main's PSRAM but
  after the FLAC update (above), and the owner moved the resident set to
  internal RAM. **The move's re-run** (2026-11-17, the same sequence,
  main's firmware beside it) matched main's PSRAM to the byte at every
  `D` and join line; then a short M (the records' save after the 24th
  play's slot and after the 48th, 91 ms each; 70 slots, none lost) and
  `Hs` (143 ms); then, with the headphones linked, OPUS.md's G5, 3.8's
  walk and a whole Rescan under a Bluetooth play (the figures above; the
  plan's 5.14, "Its device re-run"). **B1** (2026-11-17, the move, main
  as the control): the hold's split (above); I's full log (a start
  waiting 4.39 s, the save 143,856 B in 2,487 ms), I-2's compaction
  (1,384 ms) and M2 (the records' save due under a library update's
  fence ran after it came down, 225 ms) as planned. **Fix A + G**
  (2026-11-18, 94cdf0c and d4a5357): `D` and the join main's to the byte
  on the I-3m-like and full-log boots, every take Closed; a full log
  (c1-i1) saved 143,872 B in 2,584 ms, the expectation's size, rows and
  HEAD, its start waiting 4.45 s, and the next boot compacted in
  1,336 ms; the after-stop split that run showed is main's own (C3/M3:
  the card's boot walk, carving while a decoder is open). **M-full** on
  a card with one free cluster (B2): 17 failed records' tries, behind
  once the records were full, every slot written, `Hs` refused, and each
  failed try after the first held the loop about 5.3 s (d4a5357, before
  #63: Costs, above).
  E ran on S1 as first built in round 2 (2026-11-12) and passed: the
  boot's save, 15,448 B, before `plays.jnl`'s trim, the next boot
  nothing new; F's first half ran; G never ran. **The head with #62**
  (6e09a55, 2026-11-18 to 19): E passed on the rework (b3h-e: the boot's
  save, generation 4, 60,848 B in 240 ms with M-full's 39 slots and B2's
  4, before both log files were trimmed; HEAD and MARK the expectation's;
  a 0 B `stats.tmp` B2 had left removed by the read), K passed (b3h-kcap,
  the log's cap at 8: each rotation's save, 245 and 243 ms, before its
  delete; the next boot 31 slots more, none lost or twice), and C3h/M3h
  equalled main 89188f4's five `D` lines to the byte. In G5's
  play-before-link order main 89188f4 alone read 35,916 B (g5h-main1b);
  the head never linked. **The merged build** (985f4a9, main 987216f
  beside it, 2026-11-19): C4/M4, every `D` and the join equal to the
  byte; G5 linked, silent mode 42,808 B (main 45,140 B), a real stream
  50,764 B (main 52,872 B); visit A (a long log re-seeded: a track's 4 KB
  stdio buffer opened inside the ranges' hold, a long log's arena hold
  with a start waiting, the compaction's boot), `D` equal to main's to
  the byte, every take Closed; visit B (one free cluster, #63 in), 17
  failed records' tries at 98-191 ms each, the boot's save 5,523 ms (the
  first allocation after the computer's fill); visit C (the card freed,
  fatscan and chkdsk clean), the next boot's fold of the 43 slots above
  MARK (s1mv-a4rot2's last 4 and M-full's 39), none lost or twice. 0 underruns and 0 breaks in every run on 985f4a9.

---

## 4. mStream's API: what the transfer uses, and the additions

The user's note of 2026-10-01 put the first version in mstream-terminal
with no new mStream APIs. **That holds:** the routes below are enough for
the whole contract when the software reads the tags from the card bytes
(2.7). The additions in 4.2 are upgrades, each with a fallback.

### 4.1 What it uses today (mStream 6.27.0 or later; READ at 926b97b1)

| Need | Route | What to know |
|---|---|---|
| Sign in | `POST /api/v1/auth/login` → `{token, vpaths}` | API calls carry `x-access-token`; `/media` and `/transcode` take `?token=`. The terminal's client does all of this already. |
| Capabilities | `GET /api/v1/ping` | `sync: true` (the manifest route exists); `discovery` (embeddings switched on); `discoveryReady` (some exist); `transcode`; `supportedAudioFiles`. No stable server id (A6). |
| The file list, identity, lite metadata | `POST /api/v1/sync/manifest` `{cursor?, limit? 1-5000 (2000), ignoreVPaths?}` → `{revision, scanning, next, entries[]}` | The ETag is `revision`; `If-None-Match` on the first page gives a 304. `revision` covers the row count, max id, max mtime and the tracks with art. Entries: `filepath`, `id`, `file-size`, `modified` (ms), `hash`, `audio-hash`, `hash-v`, `format`, `album-id`, `artist-id`, `created-at`, and the lite `metadata`. `hash` is an MD5 of every byte under the server's 25 MB threshold, a sampled digest above it. `scanning: true`: a missing path is not a deletion. |
| The rest of the metadata | `POST /api/v1/db/metadata/batch` (paths in, chunked) | Adds `sample-rate`, `channels`, `bit-depth` (the conversion decision), `bpm-source`, `track-total`, `disc-total`, `composer`, the MusicBrainz and ISRC ids, the real `artists` credits. |
| The bytes | `GET /media/<vpath>/<rel>?token=` | `express.static`: byte-exact, `Range` works, so downloads resume. |
| A conversion | `GET /transcode/<vpath>/<rel>?codec=opus&bitrate=192k` | ffmpeg to a pipe: codecs `mp3`, `opus`, `aac`; bitrates 64k, 96k, 128k, 192k; no sample-rate option; pictures dropped (`-vn`); text tags through ffmpeg's default mapping; streamed with no length and no resume. **The player plays mStream's Opus output sample-exact and gapless** (OPUS.md), so Opus 192k is the conversion that needs nothing new. An MP3 to a pipe probably gets no Xing/LAME header (ESTIMATED, not tested), which makes its length a CBR estimate. |
| Covers | `GET /album-art/<file>`; `HEAD /media/<vpath>/<dir>/<name>` | The original image (`?compress=l` and `?compress=s` serve 256 px and 92 px JPEG copies when made). Folder images can't be listed; the software probes the names (2.14.2). |
| Plays (the play log, 2.20) | `POST /api/v1/stats/plays` `{client, plays: 1..200}` (READ at 926b97b1) | Each play: `id` (the client's idempotency key, at most 128 characters; a repeat comes back in `duplicates`, another user's id is invalid), `filePath`, `startedAt` (backdated: at most 5 minutes ahead, within the retention, 24 months by default), `playedMs`, `outcome`, optional `durationMs`, `source`, `pauseCount`; a federated track's `peerId` and `track` snapshot. A real account only: a federation key or a guest gets 403. Answers `{accepted, duplicates, rejected}`. |
| Embeddings | `POST /api/v1/discovery/local/embeddings` `{filePaths: 1..8}` | `{model:{id,version}, dim, tracks:[{filePath, audioHash, notAnalyzed, embedding}]}`, the embedding base64 of 1,280 little-endian float32, L2-normalised. 403 when discovery is off; **one unresolvable path fails the whole call (404)**, so only manifest paths are sent. For 10k tracks: about 1,250 calls and 68 MB of base64, 1-3 min on a LAN (ESTIMATED). |

Not usable for the table: `/discovery/local/similar/tracks` ranks against
the server's whole library (at most 100), not the card's selection.

### 4.2 The additions, best first

None is required for v1. Effort is ESTIMATED, in agent-days on mStream,
with tests.

| # | Addition | Why | Fallback without it | Size |
|---|---|---|---|---|
| A1 | Manifest entries gain `bpm-source`, `sample-rate`, `channels`, `bit-depth`, `track-total`, `disc-total` and `art-source` (`album_art_source`); all are on `t.*`, which the query already selects. A ping key `syncManifest: 2`, `sync: true` kept. | Removes the `metadata/batch` round trips; tells analysed BPM from tag BPM and folder art from embedded. | `metadata/batch` per page. | 0.25 |
| A2 | Bulk embeddings: the cap from 8 to 256, `audioHashes` accepted as well as paths, optionally `Accept: application/octet-stream` (dim × 4 bytes per row). | 1,250 calls become 40; 68 MB becomes 51 MB. The planned route for AutoDJ's embeddings, whenever convenient (the user's D3, 2026-10-13). | 8 per call, 4-8 calls in parallel. | 0.5 |
| A3 | A `rules` block on the manifest's first page: `artistSplitExceptions` (admin-only today, default empty), the split delimiters, the ignored articles, `albumArtPriority`, the scanner engine and its lofty version, the schema version. | Stage B's credits and any later rule change agree on both sides without a code change. | The defaults in part 5. | 0.25 |
| A4 | `includeImages: true` on `POST /api/v1/file-explorer`, returning `.jpg`, `.jpeg` and `.png` names with sizes. | The folder-first cover source exact, "the largest other .jpg" included. | HEAD probes of the named files. | 0.25 |
| A5 | `/transcode` bitrates 256k and 320k, and an optional `sampleRate`. | MP3 as the conversion target, if wanted over Opus (part 7, U3). | Opus 192k. | 0.25 |
| A6 | A stable server instance id in ping. mStream already makes one (`discovery.mdns.instanceId`, a random UUID in its config, sent only over mDNS). | Binds a card to a server (MSMF `serverInstance`) without storing a URL or a token on the card, whichever URL reaches it. | serverUrlKey, the hash of the base URL (2.5.1), which v1 always writes; a second URL for the same server asks once. | 0.25 |
| A7 | Raw per-file tags in the manifest (`tag_album`, `tag_album_artist`, `tag_compilation`, the release id, raw credits). | Only if a route ever needs the file's own tags without its bytes. A transfer downloads the bytes and reads them, so likely never. | Reading the bytes (2.7). | 0.5-1 |
| A8 | A server-side table, `POST /api/v1/sync/autodj` (autodj research section 6): the selection in, one MPDJ out, built in a worker and cached. | Not planned: the terminal builds the file (the user's D3, 2026-10-13); a server route would return the same bytes. | The terminal builds it (about 35-50 s of compute for the synthetic card's 19,410 tracks, MEASURED-HOST: AUTODJ-INDEX.md 12.1). | 2-3 |
| A9 | ReplayGain album gain and peaks stored (a migration and both scanner engines). | Only if the device will apply album gain (part 7, U16); the records carry it from the file either way. | The device's and the software's own reading. | 1-2 |
| A10 | A manifest `revision` that sees changes in place: add `SUM(t.modified)` to the four aggregates, or a hash over (id, modified, file_hash). | Today's revision misses a file replaced by one whose mtime isn't the library's newest, since the scanner's UPSERT keeps the row's id (2.10.2). | A full manifest read every 7 days or 10th run, and in the deep check. | 0.25 |

A1-A6 together: about 1.5-2 days; A10 a quarter day more.

### 4.3 Bugs and quirks seen (read-only; for mStream's backlog)

- `'replaygain-track': row.replaygain_track_db || null` turns 0.00 dB into
  null; `??` would keep it (`src/api/db.js`, `renderMetadataObj`).
- The manifest's `artists` is always `[artist]`, because `manifestPage`
  doesn't run the credits enrichment (`src/api/sync.js`).
- **The two scanner engines likely disagree on several genres** (not
  run): the Rust engine keeps the first Genre item (lofty splits TCON on
  NUL and "(n)" into separate items, and `Tag::genre()` returns the
  first), then splits it on `, ; /`; the JS engine joins every value. No
  parity fixture covers it (part 7, U10).
- An album-art backfill changes `revision` (it counts the tracks with
  art), so a periodic run re-plans; the software redoes only thumbnails
  then (2.10.2).
- The other way round, `revision` (count, max id, max `modified`, the
  tracks with art) misses a file changed in place whose new mtime isn't
  the library's newest: the scanner's UPSERT keeps the row's id
  (`src/db/scanner.mjs`). A client trusting the 304 keeps the old file
  (A10).
- `parse_replaygain_db` (rust-parser) strips only `dB` and `db`, so
  `-6.5 DB` reads as no gain there; the records' rule (5.3) takes any
  case.

---

## 5. The tag rules both sides follow

The reference is mStream's default scanner: the rust-parser with lofty
0.25 in relaxed mode, behind its ID3v2 repair pass (READ at 926b97b1;
the JS engine, music-metadata, runs only when no rust-parser binary
works). Both producers follow 5.1-5.3 when they write a record; the
builder follows 5.4 when it shows one. `readRules` = 1 (2.6.1) names this
version of the rules; a change that alters records bumps it, and the
device rescans its own records of an older version.

### 5.1 Which tag is read

**MP3.** lofty holds the tags in the order ID3v2, ID3v1, APE; mStream
takes the primary tag (ID3v2), else the first present. So without ID3v2,
**ID3v1 beats APE**; APE is read only when there is neither.

- **The ID3v1 fill:** unless the chosen tag *is* ID3v1, a present ID3v1
  fills a blank title, artist, album or genre (empty or whitespace only),
  and an absent year or track number. ID3v1 strings are trimmed of
  whitespace, whether they fill or are the chosen tag; its genre byte maps
  through the 192-entry table (255: none).
- **Several ID3v2 tags at the head** are merged frame by frame, the later
  tag's frame replacing an earlier one of the same id (lofty's `insert`;
  READ, not run: the parity corpus pins it). An ID3v2 is also looked for
  in junk before the first frame, up to lofty's `max_junk_bytes`.
- Fields ID3v1 can't hold (album artist, composer, sort names, ids,
  ReplayGain, BPM, key, compilation, totals) come from the chosen tag
  only.

**FLAC.** The Vorbis comments are the tag; a front ID3v2 is used only when
the file has no comment block and no PICTURE block.

**Opus.** OpusTags (Vorbis comments, across pages).

### 5.2 Text

- **Latin-1 is ISO-8859-1:** each byte becomes U+00xx, trailing NULs
  trimmed (lofty's `latin1_decode`). Bytes 0x80-0x9F become U+0080-U+009F
  in the record, *not* cp1252. A device MAY draw U+0080-U+009F as their
  cp1252 characters on screen; the record keeps them. (The Core2 does,
  and sorts and matches them as those characters too, since
  [I18N.md](I18N.md)'s phase 0.)
- **UTF-16** with a BOM, and UTF-16BE; **UTF-8**.
- **Repairs** (mStream's ID3v2 repair pass): invalid UTF-8 becomes U+FFFD
  per maximal invalid subpart (as Rust's `String::from_utf8_lossy`); an
  odd-length UTF-16 frame's stray byte and an unpaired surrogate become
  U+FFFD; a frame running past the tag's end is cut there; a v2.4 frame
  size that isn't syncsafe is re-read as a plain integer when that lands
  on a frame boundary; v2.4 tag-level unsynchronisation is undone frame by
  frame.
- **Several values:** an ID3v2 text frame splits on NUL in every version
  (an empty trailing value dropped); a Vorbis key repeats.
- Then 2.3.6 applies: control characters to spaces, empty values dropped,
  repeats dropped, the length limits.

### 5.3 What a record holds, field by field

| Field | Rule |
|---|---|
| title | The first Title value, as is (not trimmed, not folded). |
| artist | Every TrackArtist value (TPE1, ARTIST), as is. |
| album | The first Album value, as is. |
| albumArtist | ID3v2: the TPE2 values; if none, the first non-blank TXXX `ALBUMARTIST` or `ALBUM ARTIST` value. Vorbis and APE: the `ALBUMARTIST` and `ALBUM ARTIST` values. |
| genre | Every Genre item, each translated: ID3v2 TCON's `(n)` and `(n)Refinement` to the names of the 192-entry table, `RX` to Remix, `CR` to Cover; an ID3v1 genre byte through the table. The split on `, ; /` is the builder's (5.4). |
| composer | Every Composer value (TCOM, COMPOSER). |
| sort fields | The first value of TSOT/TITLESORT, TSOP/ARTISTSORT, TSOA/ALBUMSORT, TSO2/ALBUMARTISTSORT. |
| mbAlbumId, mbRecordingId | lofty's MusicBrainzReleaseId and MusicBrainzRecordingId items, trimmed; empty is none. |
| year | The Year item, else RecordingDate (ID3v2.3 TYER reads as TDRC; Vorbis YEAR is Year, DATE RecordingDate): after leading whitespace, the first four characters must be ASCII digits, and they are the year; otherwise none. Then the ID3v1 fill. |
| track, trackTotal, disc, discTotal | lofty's readers first ("N/M" in TRCK and TPOS; Vorbis TRACKNUMBER, TRACKTOTAL or TOTALTRACKS, DISCNUMBER, DISCTOTAL or TOTALDISCS); else the raw string split once on `/`, each part trimmed and parsed as an integer; anything else (`A1`) is none. 0 is none; values above 65,535 are 65,535. |
| durationMs | The producer's measure, within ±100 ms of the played length: the device's helpers trim the MP3 encoder delay and padding (GAPLESS.md section 4), lofty doesn't (frames × samples per frame ÷ rate); FLAC from STREAMINFO; Opus from the last granule minus the pre-skip. |
| bpm10 | Vorbis `BPM`, else ID3v2 `TBPM`: a decimal by the number rule below, rounded to an integer, kept only from 20 to 300 (mStream's rule: round first, then the range); bpm10 = that × 10. (The server's analysed BPM, 2.7: round(bpm × 10), BPM_ANALYSED.) |
| camelot | TKEY, or Vorbis `INITIALKEY` or `KEY`: trimmed, its first 12 characters, matched case-insensitively against the aliases of mStream's `CAMELOT_TO_KEYS` (`src/api/random.js`: `8A`, `A minor`, `Am`, `Amin`, …); no match is 0. |
| ReplayGain | `REPLAYGAIN_TRACK_GAIN`, `REPLAYGAIN_ALBUM_GAIN` (TXXX, Vorbis, APE): one trailing `dB` stripped (any ASCII case), then a decimal by the number rule below, in hundredths of a dB; outside the i16 range: absent. The peaks `REPLAYGAIN_TRACK_PEAK`, `REPLAYGAIN_ALBUM_PEAK`: the number rule in ten-thousandths, saturating at 65,535; negative: absent. Opus `R128_TRACK_GAIN` and `R128_ALBUM_GAIN`: an integer (`[+-]?[0-9]+`) in the i16 range, converted by 2.6.4's integer formula (RG_FROM_R128). mStream reads only the track gain; the record keeps all four. |
| compilation | TCMP or COMPILATION: `1` or `true` (any case) is 1; `0` or `false` is 2 ("said no"); anything else, or none, 0. mStream keeps only "yes". |
| picture | Every non-empty embedded picture is seen, except a compressed or encrypted ID3v2 frame; the elected one is the first front cover (type 3), else the first picture. Its anchor, stored length, type, MIME and coding (2.6.4) are recorded; its image is never decoded or kept by the scan (the device reads through its bytes only inside a v2.2/2.3 tag under tag-level unsynchronisation, where the frame after it is found no other way: 3.3.8). |

**The number rule** (both producers, so the f32 of the ESP32's FPU, the
f64 of Rust and a JS `Math.round` can't disagree):

1. Trim ASCII whitespace (space, tab, LF, FF and CR: Rust's
   `is_ascii_whitespace`, so not VT); for a gain, strip one trailing `dB`
   in any ASCII case, and trim again.
2. The rest MUST match `[+-]?([0-9]+(\.[0-9]*)?|\.[0-9]+)`: no exponent,
   no hex, no `inf` or `nan`, no unit or other text after it. Otherwise
   the field is absent.
3. **Exact decimal arithmetic, no floating point:** keep the integer
   digits and as many fraction digits as the scale needs (none for a
   BPM, 2 for a gain, 4 for a peak), padding with zeros; if the next
   digit is 5 or more, add one to the magnitude (half away from zero);
   apply the sign.
4. A result outside the field's range is absent (a peak saturates
   instead). An implementation stops accumulating digits once the value
   is out of range, so a long digit string can't overflow it.

So `1.005 dB` is 101, where f64 arithmetic gives 100.49999… and 100;
2.18 lists the vectors.

### 5.4 What the builder shows (the election)

These are the device's Stage A rules; a terminal view of a card would use
the same.

**Text helpers** (mStream's `src/db/name-key.js`):

- **nameKey:** collapse whitespace runs to one space and trim; fold the
  Unicode quotes (`‘ ’ ‚ ‛ ′` to `'`, `“ ” „ ‟ ″` to `"`) and dashes
  (`‐ ‑ ‒ – — ― −` to `-`); lowercase. No accent folding.
  - **Pinned for the contract** (MPDJ's artistKey and the same-song rule,
    2.13.2, are written by one side and compared by the other):
    whitespace is the Unicode `White_Space` property (Rust's
    `char::is_whitespace`); lowercase is the Unicode default full
    lowercase mapping with `Final_Sigma` (Rust's `str::to_lowercase`),
    with Unicode 17.0's tables, the version the player's
    `NameKeyTables.cpp` was made from (by `tools/unicode_case.rs`). So
    `ΣΟΦΙΑΣ` gives `σοφιας`, where a per-character `towlower` gives
    `σοφιασ`. mStream's `name-key.js` notes the gap between its own JS
    and Rust engines (U+FEFF, a few case mappings); the contract follows
    the Rust side.
- **orderName:** the nameKey of the sort tag when there is one, else of
  the name, minus one leading article from `the, el, la, los, las, le,
  les` followed by a space. The device's `textfold::compareSorted` already
  sorts this way, with accents folded too, and more (5.4's "Views").

**Per track:**

- **Title:** the record's, else the file name's (today's parse); a blank
  one (White_Space alone) is none.
- **Artist display:** the record's artist values trimmed (of
  White_Space); one value as is; several deduplicated by nameKey (the
  first kept) and joined with ", " (mStream's `credit_display`). Shown
  where it differs from the album's artist line.
- **Disc:** the record's, else the file name's (`1-01`), else the disc
  subfolder's rank as today; missing counts as 1.
- **Number:** the record's, else the file name's.
- **Length:** the record's durationMs, until the open says better.

**Order within an album:** disc, then folder rank, then number (**missing
last**, as mStream's `track-order.js`; today a missing number sorts
first), then the file name.

**Per album** (still keyed by folder):

- **Name:** the most common album value among its tracks' records (exact
  bytes); ties to the smallest by bytes (mStream's tie rule); none: the
  folder name. A blank value (White_Space alone, 5.1's word) doesn't
  vote, so an album whose values are all blank is its folder's too, never
  a blank name (`library.idx` rules 2, 3.4.3).
- **Year:** the most common year; ties to the earliest.
- **Artist line:** the most common album-artist display; else "Various
  Artists" when any track says compilation (stored in English, the album
  flagged `kVarious` and the line drawn in the UI's language:
  `library.idx` rules 5, [I18N.md](I18N.md) phase 3); else the most
  common track artist display (mStream's chain, `artist-extraction.js`);
  else the folder.
- **Discs:** the highest disc number; "Disc 2" dividers only when over 1.
- A vote counts over the album's run of tracks in a fixed scratch of 512
  candidates; a longer album votes on its first 512.

**Per artist** (still the artist folder in Stage A): the most common
album-artist display (else the track artist display) among its tracks,
when `textfold::sameName()` matches it to the folder name loosely (case,
accents, the FAT-illegal characters, one leading "The"; a letter in a
script Full folding can't spell by its Unicode lowercase); otherwise the
folder name. The display's elected ARTISTSORT comes with it. That fixes
the about 9% of artist folders that differ from the tag only in case or
punctuation (metascan section 4) without regrouping.

**Views:** artists and albums A-Z by orderName (a name's leading
White_Space doesn't count: " Zebra Songs" sorts as a Z); **an artist's
albums newest first** (year descending, no year last, then name); the
Folders view raw; no Genres view (the records keep the genres, so one
later is a rebuild). The device's order (`textfold::compare`): case and
accents folded; symbols, then digits, then letters; a name composed (NFC,
in Latin, Greek, Cyrillic, kana and Hangul) before it is compared, never
in what is stored; U+0080-009F as their
cp1252 characters (5.2), fullwidth ASCII as ASCII, Latin Extended-B and
Extended Additional by their base letters; a letter Full folding can't
spell (Greek, Cyrillic, Hangul, kana, Han...) by its script and then its
Unicode lowercase, after the digits and before the ASCII letters, so
under the A-Z rail's `#`; the kana as one script (katakana as hiragana, a
small kana as its large one; halfwidth katakana as the fullwidth),
Hangul syllables by code point with a lone consonant just before the
syllables it begins, Han by code point (`library.idx` rules 4); ties by
the bytes.

**As built (2026-10-10, [I18N.md](I18N.md) phase 0, `library.idx` rules
3):** before it, every letter Full folding couldn't spell folded to `?`,
so names in other scripts sorted by their length, scripts mixed, and
`sameName()` matched none of them: an artist folder `Кино` dropped its
tags' `Кино` and their ARTISTSORT `Kino` and sorted under `#`. Now it
sorts as `Kino`, under K. The match compares the two names' letters and
digits (not whole nameKeys), so the FAT-illegal characters still don't
count, and `Би-2` and `Ая-2`, alike before by their "2", differ; a name
with no letter or digit still matches nothing. Romanian `Ștefan` sorts
under S (it was `?tefan`, under `#`), NFD `Beyonce` + U+0301 as
`Beyoncé`. Latin and ASCII names keep their order, apart from those folds
(test_text_fold's old-against-new test over N11's synthetic card's
names). TrackName's artist drop uses the same match. The transfer is
untouched: the records keep their bytes (2.3.6), and the software stores
no collation key (2.6.5).

**For later (Stage B and AutoDJ):**

- **Genres:** mStream's list is the first genre item split on `,`, `;`
  and `/`, each trimmed, empties dropped.
- **Credits and the primary artist:** several artist values are taken
  verbatim; one value is split, ignoring ASCII case, on `" / "`,
  `" feat. "`, `" feat "`, `" ft. "`, `" ft "`, `"; "`, protecting the
  server's split exceptions (A3; none by default); then deduplicated by
  nameKey. The primary artist is the first credit.
- **The same song** (AutoDJ's rule, 2.13.2): equal
  `nameKey(artist display) + "|" + nameKey(title)` of the rows' primary
  files' records; a row whose title is blank has no song key and is never
  the same song as another (AUTODJ-INDEX.md 2.4). AutoDJ's artist key is
  the nameKey of the first non-blank artist value.

### 5.5 Where the prototype parser must change (`metascan/parsing/TagScan`)

1. **Precedence:** 5.1 (ID3v2, else ID3v1 before APE, with the ID3v1
   fill), not "ID3v2 > APE > ID3v1, filling only empty fields", and not
   the research's "never merged" (mStream's code fills from ID3v1).
2. **Several values:** lists (2.3.6), not one value joined with "; ".
3. **Latin-1:** ISO-8859-1 in the record; the research's cp1252 fix moves
   to the device: drawing (5.2), and on the Core2 its order and name
   matching (5.4), never the record.
4. **Invalid UTF-8:** U+FFFD, not re-read as Latin-1.
5. **TCON with several values:** every item kept (the research's
   "17\0Pop" fix stands); the first-item rule is the election's (5.4).
6. **Year:** four digits after whitespace, Year before RecordingDate.
7. **Compilation:** `1`/`true` and `0`/`false` only.
8. **BPM:** rounded, 20-300; key text through the Camelot table.
9. **FLAC:** a front ID3v2 only when there is no comment block.
10. **More fields:** composer, the sort fields, the recording id, the key,
    the album gain and the peaks; per-field buffers sized for 2.3.6's
    limits (the prototype keeps 159 bytes per field).
11. **The research's other fixes stand:** duplicate values across key
    aliases, v2.4 tag-level unsynchronisation, the firmware's own MP3
    duration helpers, an ASan/libFuzzer pass where a Linux toolchain is
    available.

---

## 6. Milestones: NOW (host-only) and LATER (the Core2)

Effort is in agent-days (ESTIMATED), with the project's usual review and
fix rounds and the doc updates included, and the time spent waiting for
the device excluded. Section 10 maps these to the research's M0-M8.

### 6.1 NOW: the player, host-only (about 21.5-29.5 days)

All of it is `lib/core` code with Unity tests under `pio test -e native`,
or firmware glue that is built (`pio run -e core2`, with the IRAM
`cache_guard` check) but not flashed.

| # | Work | Days | Host proof |
|---|---|---|---|
| N1 | **Built.** **The contract kit** (`lib/core/CardContract`): CRC-32, FNV-1a 64, qfp, FAT time and the skew rule; MSMF, MPTG, MPDJ and MSPD readers and writers; the root election; `device.txt`; 2.4.3's structural checks; the fixtures of 2.17 (2.18's vectors, the JSON library descriptions and their golden files), frozen for the terminal's tests | 2.5-3 | Round trips; truncation at every byte and a flipped bit per section give "absent"; each structural check broken under valid CRCs gives "absent" (no endless loop); a newer major is absent, a newer minor reads; the golden bytes |
| N2 | **Built.** **`LibraryIndex` v6 and `LibraryBuilder`**: Stage A's election (5.4), the merge (2.9), exact sizing, the inputs, LIBR roots | 3.5-4.5 | `test_library_index` extended; `LibrarySynth` with synthetic tags at the measured disagreement rates; 20k memory and build-peak asserts (walked, and T listing after a transfer); the same files from T and from D build byte-identical indexes apart from the sources and lengths within a second |
| N3 | **Built.** **The queue's remap through `queue.txt`**; `QueueModel::release()` and the exact trim | 1-1.5 | `test_queue`: a 20k remap within budget (since the queue's cap, a full queue of 5,000 from a 20k library); shuffled; the current track gone; the resume point carried; the remap after a rebuild or a boot with no library, and after a cleared queue (the file read back from its own line) |
| N4 | **Built.** **`TagStore`**: D with its device sections, `tags.jnl` (sorted chunks), `walk.jnl`, the streaming k-way compaction, recovery, the cut-rename rule (2.12.6) | 2-2.5 | A power cut injected at every write, sync, remove and rename, a rename cut between its two directory writes included; the compaction's PSRAM bounded whatever the journal holds |
| N5 | **Built.** **`CardWalk`**: the lister interface, the canonical sort (with its passes for big folders), the digests, T's freshness (the skew, Doubtful entries through `walk.jnl`, qfp, confirmations) | 2-2.5 | Fake FAT trees: shuffled order, a 3,000-file folder through a small scratch, a retag at the same size, a renamed folder, a deleted album, every stamp shifted an hour, three files shifted, invalid and zero stamps |
| N6 | **Built.** **`TagScan`, the production port** with part 5's rules; the synthetic parity corpus (2.17, item 3) | 3-4 | `test_tag_scan`: the corpus and the crafted edge files (`test/fixtures/tags`, `tools/tag_corpus.py`) field for field against the lofty reference (`tools/tagref`) at every buffer size; the anchors read back; generated files past the corpus's sizes and the read budget; truncation, mutation and generated fuzz passes (ASan only where a Linux toolchain is: a review ran one); a random differential against the reference (3.3.8) |
| N7 | **Built.** **`ScanScheduler`** and the `LibraryWrite` blocker | 1-1.5 | Like `test_idle_policy` (3.3.9) |
| N8 | **Built.** **`SectorCache`.** Optional: a host FatFs model (vendored FatFs on a RAM disk) counting sector reads per walk and per open on a 20k tree of the user's shape (part 7, U14: vendoring is a download; the user said yes). Both built (3.2.7) | 1 (+1) | LRU, bypass, write invalidation, a random model check (`test_sector_cache`); the model (`test_fat_model`, `tools/fatmodel.py`) checks metascan's 56 sectors per open before L0: 58.0 on N11's card, 3.5 with the cache's 256 sectors |
| N9 | **Built.** **The catalog, the UI and the texts**: `TrackCatalog`, `LibraryPage` rows, `UiText`, `SleepTimer`'s `kLoose`, the console's `g*` commands (3.7) | 1.5-2 | `test_ui_library`, `test_sleep_timer` |
| N10 | **Built.** **Firmware glue, built and not flashed** (3.8): the FatFs lister, the diskio wrapper, the card worker, streamed JPEG input, transfer thumbnails, `device.txt`; with them the boot of 3.2.2, the walk, the compactions and the scan under N7's scheduler, the status line and toasts, and a first update step on the loop | 2-3 | `pio run -e core2` and `core2-dio` with every guard (`cache_guard`, `flash_guard`); `test_card_jobs`: the boot's table, the root, the jobs on fake cards (a hand-filled card walked, scanned and built; a transfer card; a bad T; a full journal) |
| N11 | **Built.** **A synthetic big card** (`tools/synthcard.py`): about 20k tiny tagged MP3, FLAC and Opus stubs in the user's shape, with no real names, for L0 without the real library (the user writes it to a card: 6.3's C2) | 0.5-1 | Its own tag dump through N6: `tools/test_synthcard.py` (27 tests: the shape statistics, determinism, stubs read back by its own parsers, by ffprobe and by the repo's through `tools/synthcard_probe.cpp`, N6's TagScan among them; `--copy-to`'s refusals) |
| N12 | **Built.** **`LibraryUpdate`**, the boot decision and the update step as a portable state machine (3.2.2, 3.4.2): the decision table with `library.tmp` recovery and the build-at-boot marker, the safe point, the memory check and deferral, the build as a card-worker job with the scan and compaction paused until the save, the fence on the loop's readers, Thumbs' pools and the queue released and restored, the restart from D alone; and its glue in `Library.cpp`, `main.cpp` and the UI's "Updating library" state, built and not flashed (N10 built the decision table, the marker, a first safe point and memory check, and the update step on the loop: 3.8). With it the Output tab's Library row and its Rescan button (3.3.6), and the compaction's 13 KB stack frame cut to 1 KB (3.9) | 1.5-2.5 | `test_library_update`, like `test_idle_policy`: every row of 3.2.2, `library.tmp` after a cut, a deferral then a boot that builds, a track end near the safe point, a compaction request during a build, a bad T found at the end of a build, a power cut at every step (each way a card comes back), the fence at every read and allocation of the build, a card that fails mid-build, the worker's task before the fence, the marker's build out of PSRAM; `test_gapless_player`: a track that ends inside the fence starts nothing, a join inside it is kept, the queue's edits refused; `test_queue`: a queue that can't be carried (3.9) |
| | **Total** | **about 21.5-29.5** | |

**Order:** N1, then N2 and N3: they fix the shared format (which unblocks
the terminal's tests) and the builder both producers feed. Then N4, N5
and N6 in parallel; then N7-N10 and N12; N11 before the device session.

### 6.2 NOW: the transfer software (mstream-terminal; a proposal for its team)

All testable on a PC with a folder standing in for the card (or a FAT32
card in a reader), and an e2e leg against a canned server. If the contract
is adopted as written:

| # | Work | Days |
|---|---|---|
| S1 | Client methods for `sync/manifest`, `metadata/batch` and `local/embeddings`; card detection (removable FAT32 only; refuse exFAT, NTFS and GPT, saying why) | 1 |
| S2 | The path rules (2.8.3), the per-OS names (2.8.5), the planner (2.10.2: pairing, per-component matching, moves, the guards), the download, conversion and read-back pipeline, the FAT-time recipes (2.3.4), the server key (2.5.1) | 3-3.5 |
| S3 | The reference reader: lofty 0.25 with part 5's rules ported from the rust-parser (GPL-3.0 to GPL-3.0-only is fine) | 1-1.5 |
| S4 | The MPTG, MSMF and MSPD writers, generations, checkpoints, recovery and the cut-rename check (2.12), 2.4.3's checks in its readers, against the shared fixtures | 2-2.5 |
| S5 | Covers: the folder-first source (2.14.2) and MPTH thumbnails with the `image` crate it ships | 1 |
| S6 | AutoDJ: embeddings, the exact levels and the strided selection over the selection only (an f64 matrix product with a guard band, or the rule on threads; no new crate), the MPDJ v2 writer against its fixtures (AUTODJ-INDEX.md 12, 13) | 1-1.5 |
| S7 | The page (a `mstream-player device card` command, later a page in the GUI's MP3 Player tab) and the e2e leg | 1.5-2.5 |
| | **Total** | **about 10.5-13.5** |

**Optional mStream work** (another repo, not this run): A1-A6, about
1.5-2 days; A8 2-3; A9 1-2.

**Outside this plan's totals:** the device's AutoDJ engine (the autodj
research's M2, 2-3 days host-tested, and M3, 1.5-2 days with the device;
AUTODJ-INDEX.md 11.8 lists what it holds; built 2026-10-13/14 with its UI:
docs/AUTODJ.md);
the embedded-cover decode beyond JPEG (PNG, progressive: metascan's M6).

### 6.3 LATER: needs the Core2 (about 4-7 days, one batch; flashing needs the user's go-ahead)

| # | Work | Days | Device checks (console lines) |
|---|---|---|---|
| L0 | **The M0 bench** on a full FAT32 card (the real library, or N11's) | 0.5-1 | ms per sector; open time at entry 1, 350 and 700 of a 705-entry folder (N11's probes: 4, 55 and 108 card reads in the model, 3.2.7); the stock walk against the 89-148 s model; PSRAM free with the UI up |
| L1 | **The sector cache on** | 1-1.5 | A write soak with the cache on (resume saves, thumbnails, the queue, `library.idx`); the SD write bench unchanged; a remount |
| L2 | **The boot and the validation walk** | 0.5-1 | Browsable in under 3.5 s at 20k; the walk about 10 s; 0 underruns over MP3, FLAC and Bluetooth during the walk |
| L3 | **The scanner** | 1-1.5 | Per-file and full-scan times idle and playing, and on the Dance page; 0 underruns; a reboot mid-scan resumes; the stack's high-water mark; the lowest internal RAM in Bluetooth mode; the loop's `pass_max` during a scan; the battery percent |
| L4 | **The update step at 20k** | 0.5-1 | The PSRAM peak and the largest block; the build's time on the card worker and the fence's (against 3.4.2's 11-14 s: since N12 the loop stays live through it) and the save; a deferral and the boot that builds; the queue, the resume point and a gapless advance survive; the card worker's stack high-water mark during a build (3.9's estimate: about 4.5 KB used at worst); a track that ends inside the fence starts nothing |
| L5 | **The UI at 20k** | 0.5-1 | Scroll smoothness; the status line's cost; streamed covers; the loop's `pass_max` and touch latency while the scan runs |
| | **Total** | **about 4-7** | |

Then, when the parts they need exist:

| # | Work | Days | Device checks |
|---|---|---|---|
| L6 | **Embedded JPEG covers** (2.14.3, step 3; most of it is written in NOW) | 1.5-2 | Decode times idle and during MP3 and Bluetooth; 0 underruns; the worker's stack and internal RAM unchanged |
| L7 | **End to end:** a card filled by the terminal on a PC, then booted | 0.5-1 | No scan of the software's files; the index equal to the host build's from the same card image; the listener's own album scanned; a pulled-card recovery |

**Needs a card, not the Core2** (can run before the Core2 is free, if
the user prepares the card and the machines):

- **C1:** the FAT-time recipes (2.3.4) on a real FAT32 card in a Windows,
  a Linux and a macOS reader, including a DST change; and the names
  (2.8.5): on each OS, create a non-ASCII name (`Café`, an NFD spelling
  made on Linux, a case-only rename), list it through the software's
  rule, and compare it with the bytes the card stores, read by a host
  tool that decodes the directory entries as FatFs does: 0.5 day per
  OS.
- **C2:** N11's synthetic 20k card written by the user, ready for L0.

#### 6.3.1 The runbook (N10's console lines)

What the batch runs, in order, and what each line should say. The
expected figures are this document's (ESTIMATED unless marked); a line
that differs by more than the range is a finding to record next to it.
Serial at 115200 (the console of README); commands end with Enter.

**After every command** ended with Enter (and `l`, `s`): `[console] <the
command>: the loop task's stack: N B never used during it (of 8 KB; M B
the lowest since the boot)`. N at least 1,536 everywhere (the line says
LOW under it: record the command and its card's state), and no `Stack
canary watchpoint triggered (loopTask)` in the whole log; at least about
3.5 KB after `gs`, 3.0 KB after `gt` (its tag scan reading inside an
ID3v2 or APE tag: about 5.1 KB used, the 2026-10-09 review; the probes'
plain files about 3.9 KB left), 3.8 KB after `gl` and `glw` (ESTIMATED
worst cases: about 1.6 KB less if the SD driver logs a card error during
it), 4.4-5.1 KB after the others (ARCHITECTURE.md, "The loop task's
stack"). M: about 2,000 B after the first boot on N11's card (the
boot's compaction; 2,008 B MEASURED on df92c01, about 500 B more since
the review's `Container::open()`). The boot's compaction with the SD
driver's log line on top (a card error during it) is ESTIMATED at about
1.5-1.7 KB left: M under 1,536 after an `sd_diskio.cpp` line during a
boot is a finding to record with that line, under 1,024 a failure either
way. `ui`'s `[ui] loop task stack: N B never used since the boot` is M.

**Before.** The core2 (QIO) build of `feature/metadata` at N10's commit or
later, flashed with the user's go-ahead. The card: N11's synthetic 20k
card (`tools/synthcard.py`, seed 1: no `/.mstream`, every file the
listener's), or the real library. (A card that already ran an earlier
firmware of this branch: the first boot after the 2026-10-09 run 4's
fixes finds library.idx Outdated, `rulesVersion` 2 (3.4.3), and builds
from the records once, about 11-14 s at 20k before the UI; the next
boots load.) The first boot of this firmware on a fresh card walks
/music and saves; the console's first lines say so, in this order:

- `[storage] SD card on FatFs drive 0; the sector cache: on (256 sectors,
  135168 B of PSRAM)`
- `[storage] the card's identity: N sectors, sector 0 CRC xxxxxxxx, boot
  sector L CRC xxxxxxxx` (since 2026-10-09: the guard, 3.8; L is the
  partition's first sector)
- `[lib] /music walked: N files in M ms (add A ms, finish F ms)`
- `[lib] /.player/device.txt written (firmware 0.7.0-...)`
- `[lib] the card: no transfer data (none on the card); D none (0 records,
  0 journal chunks), read in R ms + D ms`
- `[lib] library.idx outdated: walk /music (an older version's, and no
  records) in N ms (header H ms)` on a card 0.7.0 used (its
  `library.idx` is v5); `[lib] library.idx missing: walk /music (none
  yet, and no records) in N ms (header H ms)` on N11's fresh card. N is
  the walk's time (the line above's M).
- `[lib] N tracks, A artists, B albums; P B of PSRAM; browsable M ms after
  the mount; internal RAM ...`

**The SD bus, through the whole batch** (since 2026-10-09: `lib/SD`'s
patched driver, 3.8). No `sdCommand(): token error`, `crc error`,
`Check status failed`, `Wait Failed` or `Select Failed` line in any step,
and no walk failing on its journal's write (the 2026-10-08 run had three
token errors, each failing a walk with `the walk FAILED (error 4)`, and two
crc errors); if one shows, a `[W] ... status: R1 0x.., asked again` and
no remount, and `[card] writes the card refused and took the second time:
N; refused twice: 0`, mean the belt held where the fix didn't: record
which step, and how often. `gc`'s `writes W (... 0 failed)` at the end of
each part. While the card is out (L1's pull) the driver's lines are the
pull's: `no token received`, `Card Failed!` and `Check status failed`
then are expected, and count only from the put-back on.

**PSRAM, through the whole batch** (since the r3 fixes, 3.5): the
`[stats]` line's `pmin=` (and the `[heap]` stage lines' `min=` after
`psram free=`) is PSRAM's lowest; record its value at each part's end,
and any `[heap] FAILED: N B (caps 0x..) in <function>, task <name>;
PSRAM free F B, largest block L B` line with the step it fell in. On
6c2a928 and 062bd1f the since-boot lowest was 0 B in every session from
the first `[heap] boot` line on, with no FAILED line: the IDF's and the
Arduino core's init, before the player (3.5, B3 of run 4). Since run 4's
fixes the lowest counts from `setup()`'s first line (the `[heap]` stage
lines: `setup()`'s own, the boot's library build among it) and again
from its end, where one line says both, `[heap] PSRAM's lowest free: N B
over setup(), 0 B before it (the IDF's and the Arduino core's init);
pmin= and min= count from here`; record N. From there `pmin=` is the
running player's lowest: above 0 (ESTIMATED about 0.5-0.65 MB at 20k
with the UI up: `psram=` read 0.63-0.74 MB through compactions and
0.65-0.88 MB idle on 062bd1f), under each part's `psram=` lows; a 0
again would be the player's own, with a FAILED line naming it or a
moment the heap was full.

**L0, the bench** (the stock driver; 3.2.1, 3.2.7). Playback stopped (the
decoder's reads would count):

1. `gl`. `[bench] the card: 200 single-sector reads over the card, mean X
   ms`: 0.6-1.0 ms (3.2.1's calibration; since 2026-10-09 the patched
   driver waits for two bytes of 0xFF at each select, one byte more: a
   few µs, record it against the walk's and the scan's means in `gs`).
   `[bench] /music has N entries`
   (names: N11's card about 705 artists, the user's 705).
2. The three opens, `[bench] the open under entry K (probe P, 3 levels):
   uncached A reads in T ms; cached cold B in T ms, warm C in T ms` (the
   first file of the first folder of the artist at /music's entry 1, 353
   and 703: on N11's card a plain MP3 album, the summary's probes): A = 4,
   55 and 108 (3.2.7's model, give or take the album's own folder
   sectors), B about A (the cache empty), C about 1-3 (the artist's and
   the album's own folder sectors); T uncached about A x the per-sector
   time. These are FatFs lookups (`f_stat`). Whether the VFS's open of a
   track is one lookup or two (its `fstat()`, 3.2.7): with the card
   worker idle (after the first boot's scan, "Library updated", and `gs`
   saying `waiting for nothing`: the walk, the scan and covers read the
   card in the background, and only `gl`/`glw` wait for them), `gc0` (the
   cache off, the counts from zero), play the probe's first track from the
   Folders tab (no covers), `gc`: the card's reads of one sector against A
   (one lookup, plus a few for the file's FAT and first partial sector) or
   twice A.
3. `glw` (minutes at 20k): `[bench] the stock (forEachFile) walk,
   uncached: 19,410 files ...`: about 153,000 card reads and 89-148 s
   (3.2.7's nested walk, 153,241); 3.2.3's (CardWalk over FatFs) uncached
   about 150,742 reads (90-151 s); cached about 7,300 (9.4-12.3 s at 35 µs
   a hit). The two cached figures are what the device keeps.
4. PSRAM free with the UI up: `gl`'s last line (`[bench] PSRAM free ...`)
   or About: 3.5's 2.77-2.90 MB less the cache's 0.13 MB at 77 tracks;
   record it at 20k for 3.5's table.

**L1, the cache on** (3.2.4, 3.2.7; risk 3). `gc2` (every hit checked
against the card), then a write soak of 30 minutes or more: play with
skips and seeks (the resume point's NVS and `queue.txt` writes), queue
edits, `uiT` (every cover decoded again, its card copy rewritten), `gb`
(library.idx and a compaction), `gr` (the journal, then a compaction at
the next epoch). Then:

- `gc`: `[cache] verify: N hits checked, 0 STALE` (any STALE fails L1: the
  sector's number follows); `[cache] ... writes W (S sectors, U cached
  sectors refreshed, 0 failed)`; the hit rate during the soak.
- The firmware had no SD write bench then (the console's `gx` since 2026-10-19, docs/SWAP-MODE.md section 7): record the saves' times instead
  (`g`'s `[index] the card's boot: ... save X ms`, the queue's `q` line)
  with `gc0` and with `gc1`; they should agree within noise.
- A remount: restart. `[lib] library.idx matches the card: load (its
  inputs are the card's)` and the library as before (`g`); `gs` reads D
  whole (`D /.player/tags.bin: N records ...`).
- FatFs's own remount (the card pulled and put back, the player paused,
  `gc2` on): the next access mounts again (`gc`'s `N mounts` higher, one
  for each try while it was out, the cache emptied), the card's tracks play as before, and `gc` says 0
  STALE after more plays and queue edits. While it is out: no update
  step runs (`[card] the scan's end: its rest stopped on a read error`,
  or `[lib] the update step: the card doesn't answer (...)`, before any
  fence), the library stays,
  and the loop isn't held pass after pass (a refused chunk is offered
  again every 30 s).
- The same card back, the guard's lines (3.8): `[card] the card answered
  again (the same card): its records opened again (D present, N journal
  chunks), the card jobs begun again` with nothing under way, and no
  update step the session had already run asked again at the scan's end
  (`gs`'s jobs line: the update steps' count as before it); during the
  walk, a scan step or an update step, `[card] the card answered again
  (the same card) with a card job under way: restarting`, `[queue] saved
  now ...` (how the flush went; FAILED: `[card] the queue not saved: the restart waits for a flush
  that works ...`, flushes at 10 and 30 s at most, then the restart: the restart's wait, 3.8), the
  toast "Card back: restarting", and a boot that loads
  the library and the queue as they were (the step under way ends first,
  at most 5 s: rarely `[card] the card worker's step still under way
  after 5 s: restarting once its SD call ends`; then the boot's
  `SD card on FatFs drive 0`, never "No microSD card"). The records are
  opened again on the loop task, outside the console (no `[console]`
  line): `ui`'s `[ui] loop task stack: M B never used since the boot`
  after it, M at least 1,536 (ESTIMATED: `TagStore::open()` under
  `loop()`'s frames about 3.0 KB deep, 4.6 KB with the SD driver's log
  line on top, below the boot's; ARCHITECTURE.md, "The loop task's
  stack"). The `[stats]` line's `stack_free=` is the decoder task's, not
  the loop's.
- **Another card while on** (the guard, 3.8): note a second FAT32 card's
  `/.player` on a PC first (a card from another player, or N11's card
  with a `/.player` of its own: its files' names, sizes and times). With
  the player paused, pull the first card, put the second in, and touch
  the screen (any card access: the next track, the Library tab). `[card]
  ANOTHER CARD in the slot (FatFs mounted it again: ...): every write to
  it refused; ...; restarting to use it`, the toast "Another card:
  restarting", and the restart 1.2 s later; the boot loads the second
  card's library and queue. On the PC, its `/.player` as it was before
  the swap, byte for byte (`tags.jnl`, `queue.txt`, `library.idx`,
  `opus.idx`, `walk.jnl` unchanged, nothing new). Then the same during
  the scan (the first boot of a fresh card) and during the boot's walk:
  the same lines, no write. (A swap the runner asks for, made with the
  Core2 left on, is this too: ANOTHER CARD and its restart are the boot
  the runner waits for, not a stop.)

**L2, the boot and the validation walk** (3.2.2, 3.2.3, 3.2.5):

1. An unchanged card: `[lib] library.idx matches the card: load (...) in
   N ms` (5 ms at 77 tracks MEASURED before; 1.1-1.5 s at 20k) and
   `browsable N ms after the mount` (under 0.5 s at 77; under 3.5 s at
   20k).
2. About 2 s after the UI's first frame (the Library's status line says
   "Checking the card…"): `[card] the walk: F folders (L listings, G
   merged), A audio ...; 0 added, 0 changed, 0 gone; ...; S steps in M ms`:
   G the folders with no audio at or below them, which D has no row for
   and every walk merges again (115 on N11's card); S = F + 2 (a step a
   folder: 2,593 on N11's card; 7,774 before 2026-10-09), M about 19-31
   s at 20k with the cache (3.3.9, ESTIMATED since the r3 fixes: 25-31 s
   lit, 19-23 s dark, in between by the share of the walk the screen was
   lit; 28.1 s 34% lit and 27.3 s dark MEASURED on 6c2a928; 2.7 min with
   the screen dark before 2026-10-09), under 0.05 s at 77. Then `gs`:
   `[card] walk: H slices (S walk steps), mean m ms, longest l ms`:
   walk steps a slice, S/H about 1-3 lit (an 18 ms slice takes the next
   folder only while the time so far and the last folder's fit in it,
   `CardJobs::sliceGoesOn()`: 2 at 8-9 ms a folder, 3 under 6 ms; about
   1.7 in 6c2a928's lit part), 20-40 dark (8-9 ms a folder on the
   worker), m near the slice (18 ms lit, 250 ms dark since
   the r3 fixes; 60 ms before), l under about 100 ms lit, 350 ms dark (a
   slice and one unit; a 3,000-file folder's pass, 0.3-0.6 s, is the
   exception). The same walk with the screen dark: `gs0`, then `gw`
   once it is off (30 s after the last touch; console lines don't wake
   it, and the console's line is input for 0.5 s only), M again and
   `gs`. Record how long `Bluetooth` held its start (`gs`'s waits; about
   13 s on 2026-10-08 while remembered headphones were paged).
3. During the walk, play MP3, then FLAC, then on the headphones: the
   `[stats]` line's `underruns=` doesn't move and `pass_max=` stays near
   its figure without a walk; `gs`'s `[card] waited (s):` shows what the
   walk yielded to. With the screen lit (the walk's slices at priority 1
   since 2026-10-09), tap and scroll during it: no lag past a pass (a
   touch or a moving list cuts the slice after its folder and drops it to
   0), `gs`'s `input` and `a list moving` waits grow, and the `[ui]
   scroll:` lines and the Dance page's frame rate match the same without
   a walk.
4. A hand-copied album added on a PC (12 files): the walk says `12
   added`, the toast "Found 12 new tracks", the status line "Reading tags
   0 / 12" then "Updating library…", and `[card] the update step (the
   scan's end): the library is rebuilt`; the album shows with its tags.
5. 200 files or more added: `[card] the update step is asked (the walk
   found new files)` right after the walk (U11): the files show by their
   names first, with their tags after the scan.
6. A walk that fails (a write the card refused, as on 2026-10-08): `[card]
   the walk FAILED (the journal's write) after N steps: nothing of it
   counts (walked again in 60 s)`, with `; no update step until a walk
   lists the card` on a card no walk has listed (a first boot's, a fresh
   card's whose records are none yet included: the 2026-10-09 review),
   then `[card] the walk again (retry 1 of 2)` a minute later (none if a
   `gw` or `g0` walk ended in that minute). The scan goes on (the playing
   track, the queue's); at its end `[card] the update step (the scan's
   end) waits: the walk failed, and the card's records don't list it yet`.
   The library keeps every track (the Library tab, `g`) through it and
   through the next boot, and no "Updating library" fence comes before
   the walk that lists the card.

**L3, the scanner** (3.3; risk 7). N11's card from a fresh `/.player`
(delete it on a PC: every file the scan's). `gs`'s waits, steps, stack
and internal RAM are totals since the boot or the last `gs0`: type `gs0`
as each condition starts (idle, MP3, FLAC, the headphones, the Dance
page) and `gs` at its end.

1. The first boot walks /music (the line above), the walk adds every file
   (`19,410 added`, no toast: none is new to the index; `2593 steps in M
   ms`, M about 20-30 s: 3.3.9, ESTIMATED, `walk.jnl`'s 4 KB blocks and
   their `f_sync`s, some 430 at 20k, in it; `gs` right after it: the walk's
   slices as in L2.2, the syncs inside the longest), and the scan
   reads them: "Reading tags N / 19,410". `gs`: `[card] scan: S steps (F
   files), mean m ms, longest l ms` and the jobs line's `the scan ~x ms a
   file`: x about 8 ms idle with the cache (7.5-8.7), about 18 ms while
   playing; m near the slice (18 ms lit, 60 ms dark); l under 100 ms. The
   whole scan (the status line's start to "Library updated", less the
   compactions, the build and what held the worker: the reading): 2.6-3.0
   min idle with the screen dark (3.3.9, ESTIMATED; at least 7 min before
   2026-10-09), about 6 min lit (in between, by the share of the time the
   screen was lit: its `[screen] ... -> off` and `-> bright` lines); 3-6
   min playing.
2. The same while playing MP3, FLAC and on the headphones, and on the
   Dance page: `underruns=` doesn't move; `gs`'s waits show the ring,
   track changes, decode passes.
3. A restart mid-scan: `gs`'s rows count `tags.bin` alone, so before the
   first compaction (about 2,400 files) D's Pending rows look unchanged;
   compare `gs`'s `[tags]   journals: tags.jnl N B` before and after the
   restart (kept), and `[card] jobs: ... N files read` once the scan ends
   after it: the files the first session hadn't recorded, and at most the
   last 100 (or 5 s) again, plus the loop sources' tracks (the playing
   track, the queue's next 200, the Library tab's page) whose records the
   journal already has: the index loaded says Pending as `library.idx`
   saved it (the rest's View skips them). The status line's M after the restart is that
   index's Pending count (every file, on a walked card's first index), not
   the files left.
4. The worker's stack: `gs`'s `[card] the worker: ... its 7.5 KB stack's
   least left N B (this life L B)` (the least over every life of the
   task since `gs0`: 1 KB left at least; less is a finding: the stack
   grows before release). Internal RAM: the same line's `lowest X B while
   a step ran` in Bluetooth mode, against the 50 KB the soaks kept.
5. The loop: the `[stats]` line's `pass_max=` and the scroll lines' frame
   times during the scan (L5's too), with the screen lit (the scan at
   priority 0) and dark (at 1: `pass_max=` against the same without a
   scan), and the Dance page's frame rate while it scans.
6. The battery: on battery below 10%, `[card] the battery is below 10%:
   the scan waits for USB or 15%`, and `gs` says `waiting for the battery
   (below the floor)`.
7. Compactions: `[card] compaction done: N records ...` at most every
   3,200 files (`append()` refuses a 33rd chunk of at most 100 files),
   about every 2,400 (`tags.jnl` reaching 512 KB first: 8 in 20k on the
   host, 3.3.7); `gs`'s `[card] compaction: S steps, mean m ms, longest
   l ms`: about 20-25 s at 20k with the screen dark (priority 1), 25-40 s
   lit (0, ESTIMATED), in between by the share of its span the screen was
   lit (3.3.7: MEASURED on 062bd1f, run 4, 22.5 s mean and 25.1 s longest
   dark, of which HIDX's sort in 4 KB reads now takes about 0.5 s off;
   6c2a928: mean 94 s, longest 107 s); one with no chunks or few (a
   Rescan's, the update step's own) about 17-20 s dark (20.8 s for the
   Rescan's on 062bd1f, about 2.5 s less now). Each compaction's own line,
   `[card] the compaction's time: T s (the step S s, priority P): the
   first pass a s, the second b s, HIDX's sort c s (N passes); the card
   meanwhile R reads (K sectors) in X s, W writes`, splits it: record a,
   b, c and N, and X against T (host model, 3.3.7: about 1,080 writes and
   5,900 reads, 16,900 sectors for the last at 20k; N 4, 7 with no
   chunks; nothing playing, or the decoder's reads count in R). The
   card's share was about half on 062bd1f (ESTIMATED from the model's
   counts at the per-command costs): what T has over X and the writes
   (about 2-3 s) is the merge's own work (both passes alike on the
   host), the next lever; record it.

**L4, the update step at 20k** (3.4.2, 3.9; risk 8). With the queue full
(Shuffle all: 5,000) and an MP3 playing. Since N12 the build and the save
are the card worker's and the loop stays live through them (at N10 the
build held it): the build's length, the fence's and the loop's own
figures through it are what L4 records.

1. `gb` (or the scan's end): `[card] the update step is asked (gb)`, then
   `[lib] the update step (gb): the fence is up; the build on the card
   worker (the loop goes on); PSRAM free X B before, Y B now` (Y over X by
   about the queue's entries (up to 120 KB), Thumbs' pools' 315 KB, the
   scan's memory, and the old index less its track table, which is kept
   for the build: about 1.15 MB of the index's 1.8 MB at 20k),
   then `[card] the update step (gb): the library is rebuilt (its save
   next, on the card worker)`, `[lib] the update step: built in N ms on
   the card worker (the loop live; the fence up F ms); PSRAM free X B
   before, Y B after, lowest Z B` and `[lib] built from the records: ...
   peak P B` (3.4.4: 1.99 MB at 20k). N against 3.4.2's reads, adds and
   finish (MEASURED on 062bd1f, run 4: 15.4 s with the screen dark and
   nothing playing, 17.5 s dark with the tone, 18.4 s lit with the probes;
   so about 14.5-16.5 s dark and idle, 17-19.5 s lit or with audio
   playing; 6c2a928's were 16.2, 18.3 and 18.8 s; a build while an MP3
   decodes is unmeasured, likely slower than the tone's: L4.1-mp3; the
   build shares the CPU with the loop: record both); F about N and a pass.
   F sets the next step's safe point (3.4.2: F + 5 s, 20-30 s): `g` prints
   it, `[index] the update step's safe point: S s left of the heard track
   (the last fence F s; the estimate E s for T tracks; a margin of 5 s,
   20-30 s)`; record S against F + 5. While a step waits for it, `gs`
   ends `; the update step is asked, waiting for the safe point (S s left
   of the heard track)` (whole since run 4's review: before, a 96 B line
   cut the clause off, and the runner's `update_asked` never saw it). The
   update step's line ends `lowest Z B during the
   fence (W B since the player started)` (`since the boot` before the
   2026-10-09 run 4's fixes): Z the fence's own lowest from
   its frees on (since the r3 review the window starts after
   `CardTasks::fenceUp()`, so Z is at most Y and is the build's margin,
   not X's level), about 0.85-0.95 MB (3.5: 0.93-0.97 MB replayed for
   6c2a928; at least 3.5's 0.7 MB; 0.95 MB MEASURED on 062bd1f), W the
   running player's lowest since `setup()`'s end (0 B on 6c2a928 and
   062bd1f, the init's: 3.5; now the player's own, under Z and `pmin=`'s
   lows; `lowest W B since the player started (no window)` if the IDF
   refused the window). Record `[lib] the update step waits for the next
   boot (...)` if it comes instead: its reason says which test failed
   (the room, or the track table fitting neither the old one's block nor
   the largest free one).
2. The loop through the fence: touch, Now Playing's time and names (the
   held copy), the volume and pause and resume act; the lists say
   "Updating the library…" and the status line "Updating library…"; a
   skip (next, prev, shuffle) gets the note "Updating the library: a
   moment"; the Queue tab offers no Edit (a selection open at the fence
   closes); the seek bar shows no knob; the
   `[stats]` line's `pass_max=` against the same without a build; 0
   underruns.
3. The save: `[lib] the update step: library.idx saved in X ms on the
   card worker` (about 1-2 s at 20k with the screen dark, at priority 1,
   2-4 s lit, at 0, in between by the share of it the screen was lit:
   ESTIMATED since the r3 fixes; 4.9-9.9 s MEASURED on
   6c2a928, 2.2 s at the boot on the loop); `g`'s `[index] the last update step
   (gb): built in ... the fence up ... saved in ...`.
4. The queue survives: `[queue] after the rebuild, carried through
   queue.txt: 5000 of 5000 tracks still there, at K` (and `(its start
   point kept)` when paused with a resume point); the playing track plays
   on and the next one joins gaplessly (`G`'s counters: no cut, no
   restart).
5. A deferral: `gb!` (the update step with its memory check made to
   fail; a short PSRAM is hard to make on purpose: the room test fails
   under about 0.24 x the index's bytes plus 106 KB free, less what the
   step frees besides the index, the queue's and Thumbs' pools' 315 KB,
   and the table test depends on the heap's blocks): `[lib] the update
   step waits for the next boot (gb! asked for the deferral)` and the
   toast "Library updates at next boot"; restart: `[lib] library.idx
   matches the card, the build-at-boot marker set: build from the records
   (a build was deferred to this boot)`, the marker gone after.
6. The worker's stack during a build: `gs0` before `gb`, `gs` after the
   save: `[card] the worker: ... its 7.5 KB stack's least left N B` against
   3.9 (since the r3 fixes' `idsort`, ESTIMATED: about 3.3-3.6 KB used,
   2.5-2.9 KB left of the 6 KB of then; 784 B MEASURED on 6c2a928, `std::sort` at its depth
   limit); under 2 KB left is a finding, under 1 KB a failure. Then a
   compaction alone: `gs0` in the scan, and `gs` after its next
   `[card] compaction done` line, before the scan's end (the scan's end
   asks for the update step at once, so a `gs` after it counts the build
   and the save too: 6c2a928's 804 B there was the build's); about 3.9 KB
   used, 2.2 KB left (2,228 B MEASURED on 6c2a928), 3.9's fix of its 13 KB
   frame.
7. A track that ends inside the fence (hearing safety): pause a track
   with about 5 s left, `gb`, and resume it while the fence is up (an
   in-fence `[stats]` line says `playing`). Gapless on: it joins the next,
   which plays on, and after the fence `G` counts the join adopted, none
   restarted. `G0` (gapless off), the same: the track ends, silence, and
   after the fence `[queue] the track ended while the library updated:
   the next one waits, paused (nothing starts by itself)`; Now Playing
   shows the next track paused at 0:00; B plays it. The paused track must
   be one the backend holds (`[stats] ... paused pos=` over 0 and `buf=`
   over 0): the first part's end leaves the next entry cued at 0:00 with
   nothing loaded, and a play inside the fence can't start a cued entry
   (it needs a path; since the r3 fixes it says `[lib] the library is
   updating: play waits`). On N11's stubs (0.65-0.75 s) play that entry
   and pause it about 0.2 s in before `gb`; if no track is held, the step
   is NOT RUN, not a failure (6c2a928's run sent the key on a cued entry,
   nothing played or ended, and the line was rightly absent).

**L5, the UI at 20k** (3.3.6, 3.7):

1. Scroll the Artists and Albums lists while the scan runs: the `[ui]
   scroll:` lines (fps, draw mean and max, ring min, `underruns +0`).
2. The status line: drawn at most twice a second; the `ui` report's fps
   with the line up and with it gone (3.3.6: 10 Hz cost 5%).
3. Covers: `[thumb] <path>: WxH at 1/n, 40 + 96 px in N ms (header and
   reads R, ...; K KB streamed)`; a cover over 2 MB decodes now; on a
   transfer card `ui`'s `[thumb] made: ... N transfer thumbnails`.
4. N9's checks: the "Disc N" divider's look (Bold accent text at y 25, a
   hairline at y 39), Now Playing's "Album · 2001" fit, `gs` and `gt` on a
   real card, the Album page's dividers keeping the playing row's reveal
   and Play from a track.
5. Touch latency and the `[stats]` line's `pass_max=` while the scan
   runs, against the same without it (`gc` changes nothing here; stop the
   scan by unplugging USB below the battery floor, or compare with the
   card's second boot, when nothing is Pending).

---

## 7. Open questions

### 7.1 For the user

The user answered U8, U11, U12, U13 and U14 on 2026-10-07 (marked
**Decided** below), and part of U1.

- **U1. One card for the whole library?** If about 19,400 files will go on
  one card, can you prepare a FAT32 card for L0: the real library, or
  N11's synthetic one written from the PC? **Answered in part
  (2026-10-07):** a spare card is ready for N11's synthetic 20k card and
  later tests.
- **U2. The card's layout.** Mirror the server's paths minus the vpath
  (proposed: Artist/Album stay at depths 1 and 2), or keep
  `/music/<vpath>/` folders as declared roots? With several libraries
  selected, merge same-named artist folders, or keep them apart?
- **U3. The conversion target** for files the player can't play (not MP3,
  FLAC or Opus; over 48 kHz; Opus with more than 2 channels): Opus 192k
  (works today, sample-exact and gapless on the player) or MP3 320k at
  44.1 kHz (needs A5)?
- **U4. A song the listener deleted from the card:** copy it again at the
  next run (a strict mirror), or treat it as removed by the listener?
  And one the listener **moved** on a PC (found elsewhere with the same
  size and qfp, 2.10.2): follow the move and keep the file where the
  listener put it (proposed), ask, or move it back?
- **U5. A software-owned file the listener edited:** keep it and report it
  (proposed), or overwrite it so the card mirrors the server?
- **U6. A card with music but no ledger:** adopt the files that equal the
  selection (same path and size, qfp checked) after asking, or always
  write beside them?
- **U7. A card filled from another mStream server**, or one whose server
  can't be told (2.11: different or unknown; on a card of several
  servers, per row: 2.5.5), or a run that would delete most of the
  ledger (2.10.2, step 5): refuse, ask (proposed), or take it over?
- **U8. Rescan tags:** should it override transfer records? Today a
  matching transfer record wins, so a retag that kept both the size and
  the time of a software-owned file stays invisible until the next
  transfer. **Decided (2026-10-07): no, the default stands:** a transfer
  record wins while it still matches (2.9;
  `LibraryBuilder::kTransferBeatsRescan`).
- **U9. Covers.** (a) The folder ranking: the device's `cover > folder >
  front > the largest other .jpg`, or mStream's `folder > cover > album >
  front`, then PNGs, then by name? (b) A cover the listener adds to a
  transfer-filled album wins over the transfer thumbnail (proposed): right?
  (c) Should the software also write a baseline `cover.jpg` into album
  folders it owns that have none, so other players show art? It would be
  an owned non-audio record.
- **U10. Several genres:** mStream's two engines likely disagree (Rust:
  the first item; JS: all). The records keep all items; should the device
  follow the Rust engine when a Genres view comes, or should mStream be
  fixed to keep all?
- **U11. New hand-copied files:** show them at once with file names (an
  extra update step, about 9-12 s at 20k, 11-14 s while an MP3 plays:
  3.4.2), or only once their tags are read? **Decided (2026-10-07): at
  once, with their file names** (3.3.3's build right after the walk; the
  tags follow at the scan's end).
- **U12. If PSRAM is short at 20k** with a whole-library queue and
  AutoDJ: drop the undo snapshot for queues over about 5,000 entries
  first, or keep file names on the card instead of in PSRAM? **Replaced
  (2026-10-07) by a cap on the queue: 5,000 entries.** Shuffle all and
  Play all on a bigger library take a random 5,000 (shuffle on) or the
  first 5,000 in order (shuffle off); an add past the cap takes as many
  as fit and is refused with a toast, "The queue holds 5,000 tracks",
  when none do (adding what fits was this design's call:
  QUEUE-MODES.md 15.3); the undo is always kept. Built and host-tested
  (QUEUE-MODES.md section 15); 3.5 has the budget. The file-names lever
  stays in 3.5's table, unused. **Then (2026-10-08) the user's answer to
  QUEUE-MODES.md 15.7:** a full queue makes room by pushing out what
  already played, oldest first, and refuses an add only when no played
  track can go (built and host-tested: QUEUE-MODES.md 15.8).
- **U13. The scan's battery floor:** 10% (proposed), lower, or a setting?
  **Decided (2026-10-07): 10%** (3.3.5: paused below 10% off USB,
  resumed on USB or above 15%).
- **U14. May a host test vendor FatFs** (a download) to count sector reads
  on a synthetic 20k tree before L0? **Decided (2026-10-07): yes** (N8's
  optional model). Built: R0.15 from elm-chan.org, in `test/support/fatfs`
  for the host only (3.2.7).
- **U15. AutoDJ's table:** K = 100 (about 6 MB per 20k tracks on the
  card)? Rows only for embedded tracks, or also rows with filter data
  only (BPM, key) for tracks not yet embedded? And random with filters
  (2.13.4): enough with the rows' BPM and key, or worth about 80 KB
  of PSRAM at 20k for a per-track filter block that covers the
  listener's own files too? **Answered (2026-10-13):** k = 169 in
  512-byte slots, the long head S84-55-169, about 10.6 MB per 20k tracks
  (the user's D1, AUTODJ-INDEX.md); rows only for embedded tracks; the
  per-track filter block is a firmware backlog item, not part of the file
  (AUTODJ-INDEX.md 11.8).
- **U16. ReplayGain album gain:** will the device apply it? If so, A9
  makes mStream agree; the records carry it from the file either way.
- **U17. "No new APIs" for v1** (2026-10-01): still the rule, or may A1-A4
  land alongside?
- **U18. The contract's home and licence:** this file and
  `test/fixtures/card/` in the player repo, mirrored into
  mstream-terminal (proposed), or mStream's docs as well? And a permissive
  licence (CC0) on the fixtures, so all three repos can copy them? The
  player is GPL-3.0-or-later and the terminal GPL-3.0-only, so the
  player's code may flow into the terminal but not back.

### 7.2 For the mstream-terminal design

- **T1. The contract itself:** adopt it, or counter-propose? Above all:
  the root file and generation-named companions (2.5), the 72-byte
  records (2.6.4), the ledger in ORIG (2.6.6), the stage folder and
  `pending.bin` (2.12).
- **T2. lofty 0.25 as the reference reader** (pure Rust, MIT/Apache;
  ESTIMATED +0.5-1.5 MB per binary). The alternative is FROM_API records,
  which can never match a device scan exactly.
- **T3. Where the selection lives:** on the card (`/.mstream/state.json`,
  so any PC with the terminal can continue), in the terminal's config, or
  later on the server so mStream's web panel can show it? The same
  question holds for the list of server keys the listener has called
  this card's server (2.5.1). **Proposed (2026-10-18, with the transfer's
  plan):** on the card, in `state.json`, with the terminal's own
  `cards.json` as a cache (a card id to its label, set and last
  revision). 2.12.7 now sets the private files' rules: the names the
  contract reserves (`state.json`, `resume.json` and `resume/`,
  `run.lock`), the names a private file must avoid, the write through
  `.new` and its recovery by `seq`, their reading before step 4's
  clean-up, a version that stops an older software, and the same rules
  for the device's future sync (2.12.4); 2.12.8 keeps partial downloads
  across runs. The card names its servers by keys and an editable
  display name, never by a URL: a PC that doesn't know the server can
  say whose card it is, but can't find the server by itself.
- **T4. The read-back:** will the software read names and FAT times back
  from the card with the per-OS recipes (2.3.4, 2.8.5: NFC on macOS, a
  `utf8` mount on Linux), compute path hashes from the names read back,
  never from the names it meant to write, and match its ledger to the
  listing one component at a time (2.10.2)?
- **T5. The checkpoint:** every 500 files or 5 minutes, against rewriting
  a tags file of about 6.9 MB at 20k?
- **T6. Records for the listener's files:** the software could also write
  records for files it finds but didn't write (a card through the terminal
  then needs no device scan at all). Proposed: no, the device keeps them;
  the software's records cover its ledger only.
- **T7. Folder images:** HEAD probes now, A4 later?
- **T8. AutoDJ:** built in the terminal (proposed; no API change) or A8 on
  the server? K, and the same-song rule (2.13.2). **Answered
  (2026-10-13):** the terminal builds it now (the user's D3), and a bulk
  embeddings route (A2) may come later; k, the selection and the
  same-song rule are AUTODJ-INDEX.md's.
- **T9. Quick Connect tunnels:** fine for the manifest and the
  embeddings, slow for gigabytes of music. Warn, or refuse a transfer over
  a relay?
- **T10. Where it lives in the terminal:** a sibling of the flasher
  (`src/device/`, compiled out of wasm), as a command and a page in the
  MP3 Player tab. The flasher's "SD card untouched" stays true: the
  transfer never uses the serial port. Its "Next: music on the card"
  text, which names `/music/Artist/Album/NN - Title.mp3`, becomes the way
  in; mStream's design cards' tag-derived `NN - Title` renaming is dropped
  in favour of the server's paths (2.8.3).
- **T11. The skew thresholds** (8 files and half of them, quarter hours,
  at most 24 h): checked on real cards (C1)?

---

## 8. Risks

1. **The big-card figures are modelled, not measured.** The per-sector
   latency, the walk and the opens decide how urgent the sector cache is
   and how long scans take. L0 retires it.
2. **PSRAM at 20k** leaves about 0.20 to 0.65 MB (a full queue of 5,000,
   its undo snapshot and AutoDJ, while a card-worker job runs, with the
   sector cache's 128 KB) since the queue's cap; it was about −0.16 to
   0.29 with a whole-library queue. The
   levers are in 3.5; fragmentation can defer a build to the next boot,
   which the build-at-boot marker makes happen.
3. **Sector-cache invalidation bugs would corrupt data.** The host checks
   it under FatFs (3.2.7: the same work with the cache and without it
   leaves the same card); L1's write soak comes before anything else
   ships.
4. **Two implementations of one format** (Rust and C++) can drift: the
   canonical order, path bytes (NFC and NFD, and how each OS lists
   them), string limits, number parsing, the AutoDJ scores. The golden
   files, 2.18's vectors, byte-identical writer tests, 2.4.3's reader
   checks and the read-back rule cover it; the parity corpus covers the
   tag rules; C1 checks each OS's listing on a real card.
5. **mStream's rules move.** The album key, the year rule and the engines
   have changed between schemas. `readRules` versions the records; A3
   would carry the server's rules; the parity corpus pins this version.
6. **PC timestamps.** Time zones, DST and 2 s rounding are absorbed by
   the skew rule and qfp; the worst case is about 2.7 min of checks once.
7. **Long scans during Bluetooth playback** are unmeasured: the ring gate
   and the back-off are the guard, L3 the proof.
8. **A track end during the update step.** The safe-point rule (the last
   pause and 5 s left, 20-30 s; no recent seek) covers it (3.4.2: the
   pause MEASURED 17.5-18.6 s at 20k with audio, run 4); past it, the
   fence's own rule (the track joins the next, or the next waits,
   paused: 3.9). Now Playing keeps its copy of the names.
9. **Retags the identity can't see:** a retag that keeps the size and the
   time, in the middle of the file. Rescan tags on the device, and the
   software's next run against the server's hashes, catch most.
10. **Licences.** The AutoDJ index is CC BY-NC-SA derived data (2.13.4);
    analysed BPM and key come from an AGPL library on the server, an
    owner question mStream already records; neither is code in the
    firmware.
11. **FAT renames are two directory writes.** A cut between them leaves
    two entries on one chain; both sides check for it before deleting
    anything (2.12.1, 2.12.6), and the software asks for a disk check.

---

## 9. The three lenses, reconciled

Three designs were written for this document (the card contract; the
device; mStream's API and the terminal) and read against the code. Where
they disagreed:

| # | Question | The lenses said | Taken, and why |
|---|---|---|---|
| 1 | How a commit becomes visible | A root file naming generation-numbered companions; a manifest written last over fixed names; `X.new` swapped per file | **The root and generation names** (2.5): it commits the tags, the AutoDJ table and the thumbnails' flags together, and on FAT the root's write is the only rename that matters |
| 2 | The path hash's input | The full card path with `/music`; the path relative to `/music` | **The full path with a literal lowercase `/music`**: the device's thumbnails already hash the index's `"/music/.../cover.jpg"` (`Thumbs.cpp`, `thumbfile::pathHash`) |
| 3 | Where the software's tag fields come from | mStream's API first, lofty for the rest; the card file through lofty | **The card file** (2.7): the manifest's `artist` and `album` are server-wide consensus spellings (`artist-aggregate.js`, `album-aggregate.js`) that a device scan can't reproduce. The API is a flagged fallback (FROM_API) and the source of what only the server knows |
| 4 | Tag precedence | "One tag, never merged" (the research); ID3v1 fills six blank fields, ID3v1 before APE | **mStream's code** (5.1): `rust-parser/src/main.rs` fills title, artist, album, genre, year and track from ID3v1, and lofty orders ID3v2, ID3v1, APE |
| 5 | Latin-1 | cp1252 for 0x80-0x9F; ISO-8859-1 | **ISO-8859-1 in records** (lofty's `latin1_decode`); cp1252 only on the device, to draw (and on the Core2 to sort and match: 5.2, 5.4), never stored |
| 6 | Several values | "; " joined (the prototype); U+001F lists; ", " joined | **U+001F lists in records**, the ", " join in the election (5.4): records keep what the file says |
| 7 | When a transfer record is fresh | Size and time within 2 s, or a fingerprint; ±1 h exactly; the uniform-skew rule | **The skew rule plus qfp** (2.3.4, 2.9), confirmations saved by the device: it covers any constant time-zone error, not only DST |
| 8 | The fingerprint | CRC-32 of the first and last 4 KiB; FNV-1a 64 of the size, head and tail | **qfp** (2.3.5), and it moves from the ledger into RECS so the device can read it |
| 9 | The transfer thumbnail's key | The cover file's path; the album folder's path | **The folder** (2.14.1): no cover file need exist on the card |
| 10 | The transfer thumbnail's source | mStream's art election (embedded first by default); the folder's image first | **Folder first** (2.14.2), the user's rule, so the transfer thumbnail can come first on the device; a cover the listener adds still wins |
| 11 | Does the device pick "the largest .jpg"? | The README says so and the code doesn't (one lens) | **It does**, in `Thumbs.cpp`'s `pickLargest()`, when no well-named cover exists and there is more than one `.jpg`; the index alone records the first |
| 12 | The device's own records | `/.player/scan.bin`; `/.player/tags.bin` | **`tags.bin`** (MPTG source 1, as the research named it), with device-private sections for the listing's status |
| 13 | The canonical order | Paths plus `/` in byte order; pre-order with siblings by name bytes | **Pre-order** (2.6.8): the two differ (`A` against `A B`), and pre-order is what a sorted recursive walk emits |
| 14 | A primary-artist field | Stored by the software; not stored | **Not stored**: it is derived (the split rules and the server's exceptions), so the builder derives it (5.4) |
| 15 | Partial downloads | `.name.part` beside the target; `/.mstream/stage/` | **`stage/`**: nothing half-written ever sits in the listener's folders, and one folder to clean |
| 16 | The generation | u64; u32 with a commit id and a card id | **u32, commitId and cardId** (2.5.2): a restored backup is told apart by the commit id |
| 17 | Normalising tag text | The software writes NFC; nobody normalises | **Nobody**, so two readers of one file write the same bytes; NFC only for the names the software creates |
| 18 | AutoDJ rows | Without an artist key or a licence; with both | **Both** (2.13): the device's artist cooldown needs a key without the tags file, and the data's licence travels with it |
| 19 | BPM's width | u8 capped at 255; u16 × 10 | **bpm10 u16**: mStream accepts 20-300 |
| 20 | `device.txt` | Only the contract lens had it | **Kept** (2.15): the software can't otherwise know what a firmware reads |

---

## 10. The other docs, and sources

### 10.1 Docs to update when this is built

- **README.md:** the library section (tags are read; the transfer
  software; what the scan costs), the cover order.
- **docs/ARCHITECTURE.md:** "Library and queue" (the boot, the walk, the
  builder, `library.idx` v6), "Storage" (the sector cache, `/.player`
  files), and the Roadmap's first three items: the sync now ships
  per-file records (this contract), not mStream-built index files; covers
  and lengths come from it; AutoDJ's index is MPDJ v2 (done 2026-10-13:
  the roadmap's item 3 names docs/AUTODJ-INDEX.md).
- **docs/AUTODJ-INDEX.md:** the AutoDJ index's own specification (MPDJ
  v2), apart from this document since 2026-10-13; 2.13 points to it and
  keeps what ties it to the contract.
- **docs/AUTODJ.md:** the device's Auto DJ as built (2026-10-14): the
  engine that reads 2.13's file, its join and memory (3.4.2, 3.5), its
  settings, UI and console, and its device checks.
- **docs/WAVEFORM-INDEX.md:** the waveform index's own specification (MPWF
  v1, 2026-11-01); 2.21 points to it and keeps what ties it to the contract.
- **docs/LISTENING-STATS.md:** the listening stats' build plan
  (2026-11-10) and their format, `/.player/stats.bin` and its base file
  (its 5.2-5.3; no software reads them), with what they change here: the
  device's files (2.11, 2.12.6), the trim (2.20.2) and the boot's seq
  (2.20.4). `tools/statsref.py` is their reference; card_fixtures.py
  writes their fixtures (`test/fixtures/card/stats`) with it. Its S1,
  the store, as built (and as reworked by its 5.14): 3.11.
- **docs/UI-SPIKE.md:** the per-track memory figures.
- **docs/GAPLESS.md** and **docs/QUEUE-MODES.md:** the update step's safe
  point and the queue's remap through `queue.txt`.
- **mstream-terminal:** its own design doc for the transfer, against this
  contract.

### 10.2 The research's milestones, mapped

| Research (metascan) | Here |
|---|---|
| M0 the bench | L0 (and N11, C2) |
| M1 big-card groundwork | N3, N5, N8, N10; L1, L2 |
| M2 TagScan, Now Playing's tags | N6, N9 (the overlay); L3 |
| M3 the scan engine and tags.bin | N4, N5, N7; L3 |
| M4 the index, Stage A | N2; L4 |
| M5 the UI | N9; L5 |
| M6 embedded covers | L6 (JPEG only) |
| M7 the sync producer | part 2 and S1-S7; 2.17's builder test; L7 |
| M8 Stage B | later; 5.4's "for later" |

### 10.3 Sources

- **The player** at cc13597: `src/app/Library.cpp`, `src/storage/LocalStorage.cpp`,
  `lib/core/LibraryIndex`, `TrackCatalog`, `TrackName`, `QueueStore`,
  `QueueModel`, `ThumbCache` (`thumbfile`), `src/ui/Thumbs.cpp`,
  `OpusOpenCache`, `NvsLayout`, `IdlePolicy`, `CardFormat`, `TrackProgress`,
  `src/main.cpp`.
- **The research** (scratchpad): `metascan/RESEARCH.md` and its prototype
  `metascan/parsing/TagScan.{h,cpp}`; `autodj/RESEARCH.md`; the AutoDJ
  index research of 2026-10-12/13 (two rounds, a critique and two checks:
  AUTODJ-INDEX.md Appendix C).
- **mStream** master 926b97b1: `src/api/sync.js`, `src/api/db.js`,
  `src/api/discovery.js`, `src/api/transcode.js`, `src/api/album-art.js`,
  `src/api/random.js` (`CAMELOT_TO_KEYS`), `src/api/server-info.js`,
  `src/db/artist-aggregate.js`, `src/db/album-aggregate.js`,
  `src/db/name-key.js`, `src/db/track-order.js`,
  `src/db/artist-extraction.js`, `src/state/config.js`,
  `rust-parser/src/main.rs` (the tag selection, the ID3v1 fill, the year,
  BPM, compilation, album-artist, genre and credit rules).
- **lofty** 0.25.1 (the cargo registry): `src/util/text.rs`
  (`latin1_decode`), `src/mpeg/mod.rs` (the MP3 tag order).
- **mstream-terminal** origin/main 2b04dbe: `Cargo.toml` (GPL-3.0-only;
  `image` 0.25, `sha2`), `src/device/page.rs`, `src/dj.rs`, `PLAN.md`;
  `claude/gui-mp3-player`: `docs/ux-contracts/mp3-player-screen.md`.
- **The test vectors** of 2.3 were computed for this document (a short
  Python check of CRC-32, FNV-1a 64, qfp, the FAT fields); the AutoDJ
  index's come from `tools/mpdj.py` (AUTODJ-INDEX.md 13), the waveform
  index's from `tools/mpwf.py` (WAVEFORM-INDEX.md 13).
