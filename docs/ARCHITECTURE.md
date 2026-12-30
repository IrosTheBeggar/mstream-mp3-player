# Architecture

A portable music player on the M5Stack Core2 (original ESP32, 16 MB flash,
8 MB PSRAM). It plays MP3, FLAC and Opus from local storage to Bluetooth headphones
or the built-in speaker, and will keep its library in sync with an
[mStream](https://mstream.io) server over WiFi.

The guiding rule is unchanged from the first scaffold: **portable logic knows
nothing about hardware.** Anything that can be tested on the laptop lives in
`lib/core/` and is covered by `pio test -e native`; `src/` holds the Core2 side.

## Layers

```
              +---------------------------------------------------------------+
  lib/core/   |  PlaybackController   PcmRing   TransportSync   ToneGen       |  portable C++17,
  (portable)  |  BtControl (StreamControl, AbsVolumePolicy)  ReconnectPlanner  |  host-tested
              |  GainRamp  VolumeMath  StreamRestart  HeadsetKeys  SinkSearch |
              |  Declicker  DeclickReader  hal/*                              |
              |  AudioTap  TapReader  BeatTracker  ClickGen  DancePose        |
              |  CrabPose  CrabArt (generated)  DanceSkin  DanceRate          |
              |  LibraryIndex  LibrarySynth  TextFold  TouchGesture           |
              |  LibraryBuilder  LibraryUpdate  CardJobs  ScanScheduler       |
              |  KineticScroll  ScrollGovernor  VScrollMap  RefillPacer       |
              |  ScanSync  ListRail    RowSlots  ListFrames  RadioLinkNotes   |
              |  ByteStream  QueueModel  QueueText  TrackCatalog              |
              |  TouchCalibration  TouchCheck  TouchRecognizer  ButtonGesture |
              |  ButtonPolicy  InputEvent  ListTouch  ListBand  ListStage     |
              |  NavModel  FrameClock  ListLayout  BitSet  TextFit            |
              |  TabBarModel  TrackProgress  JumpIndex  OggPage  OggOpus      |
              |  ThumbCache  ThumbScaler  JpegInfo                            |
              |  OutputModel  PlayGate  QueueView  PowerWindow                |
              |  ScreenPower (and WakeLatch)  AmpGate                         |
              |  SleepTimer  FadeStage  IdlePolicy  QueueSaver                |
              |  PowerChoices  TrackName  LcdPowerMode                        |
              |  DeviceInfo  BootLayout  LogoArt (generated)  RleImage        |
              |  GlyphStore  CjkGlyphs16 (generated)                          |
              |  HopFrontEnd  HostLine  HostLink  HostClock (USB visualizer)  |
              |  AutoDjEngine  AutoDjTiers  AutoDjJoin  AutoDjDriver          |
              |  AutoDjTrigger  AutoDjCommand  AutoDjView (Auto DJ)           |
              |  WaveShape  WaveBar  WaveState (the waveform)                 |
              |  MoodFilter (the mood tail, the word, the filter's rules)     |
              |  FilterGrid  FilteredAlbums (the filters' editor, Albums)     |
              |  LibrarySearch  SearchLayout  SearchBoards (the search)       |
              |  PlayLog (the play log: slot, files, tracker, outbox, gate)   |
              |  StatsFold  StatsFile  StatsGlue (the listening stats)        |
              |  StatsRank  StatsMap  PathHashWalk (their lists, their map)   |
              |  StatsVisit (their pages' snapshot, its grades, the phase)    |
              |  StatsView  StatsText  IdView (their pages; the queue's view) |
              |  EqCurve  EqStage  EqView (the equalizer: docs/EQ.md)         |
              |  ViewTiles (the Library's view tiles)                         |
              |  TextLines  PlaylistText  PlaylistFiles  PlaylistName         |
              |  PlaylistEdit  PlaylistRewrite  PlaylistUndo  PlaylistIo      |
              |  (this player's playlists: /.player/playlists)                |
              +------------------------------+--------------------------------+
                                             |
              +------------------------------+--------------------------------+
  src/        |  audio/  Core2AudioBackend (decode task), RingOutput,         |  Arduino-ESP32 3.x
  (Core2)     |          BtSink (ESP32-A2DP source), SpeakerSink (M5.Speaker) |  (pioarduino),
              |  storage/LocalStorage   app/SerialConsole   app/Library        |  M5Unified/M5GFX,
              |  app/MainConsole + ui/UiConsole (the console's commands)      |
              |  storage/CardFat (FatFs), storage/SectorDisk (sector cache)   |
              |  app/CardWorker + app/CardTasks (covers, walk, scan, update)  |
              |  app/QueueStore   ui/Input   ui/CalibrationScreen             |
              |  app/PowerProbe + app/PowerLab (power measurement, console P) |
              |  app/ScreenControl (the screen policy: backlight, sleep)      |
              |  app/BoardPower (IMU suspended, EXTEN off at boot)            |
              |  app/BoardGuard (not a Core2: says so, stops)                 |
              |  app/BoardLcd (the LCD's setup, again if a restart lost it)   |
              |  app/NvsSchema (the NVS layout's number, migrations)          |
              |  app/IdlePower (the idle power-off: setting, note, power off) |
              |  app/PowerSettings (CPU speed, Bluetooth power: NVS, restart) |
              |  ui/Ui: TabBar, ListView (ui/ListScroller, ui/PanelScan,      |
              |         ui/HotMem), Overlays, pages,                          |
              |         Fonts (VLW DejaVu + CJK store), Icons, Gfx, Thumbs,   |
              |         EmptyState, FilterSheet (the mood filters' editor)    |
              |         StatsPage (the Library tab's listening stats pages)   |
              |         SearchPage (the Library's search: its four keys)      |
              |         LibraryTiles (the view tiles), NamePad (the name pad; |
              |         UiPlaylists, UiPlaylistPick: the Ui's side of the     |
              |         playlists, the playlist picker's; UiPlaylistEdit,     |
              |         UiPlaylistEditMore, PlaylistEditor, EditBar: a        |
              |         playlist page's edit mode)                            |
              |  ui/BootScreen (the mStream logo and the version)             |
              |  app/Version (the version from git, the app description)      |
              |  app/UsbViz (the USB visualizer: a computer drives the dancer)|
              |  app/AutoDj + app/AutoDjStore (Auto DJ: its index, NVS)       |
              |  app/Waves (the waveform index: Now Playing's shapes)         |
              |  app/PlayHistory (the play log on the card: plays.jnl, NVS)   |
              |  app/ListeningStats (listening stats: stats.bin, console H)   |
              |  app/StatsLists (their lists, the pages' asks: console H)     |
              |  app/EqSettings (the equalizer's setting: NVS, BtSink, Q)     |
              |  app/PlaylistStore (playlists on the card: PSRAM, console Y)  |
              |  main.cpp: input events, Bluetooth events, UiHost             |  ESP8266Audio
              +---------------------------------------------------------------+
```

## Audio pipeline

```
 source:  /music on LittleFS (SD card later: same fs::FS code)  |  built-in tone: tracks
            └ AudioFileSourceFS (+GuardedSource for MP3)         |    └ ToneGen, ClickGen (at their own rate)
                └ PinnedMp3 (libmad, its state pinned) | AudioGeneratorFLAC (libFLAC)  (any rate: 8-96 kHz)
 decode task (core 1, prio 2, 16 KB internal stack; GaplessEngine at a file's end)
   ─► RingOutput (TrimFeed: gapless trim; RingFeed: RateConverter to 44.1 kHz, a 256-frame stage)
   ─► PcmRing (PSRAM, 64k frames ≈ 1.5 s, always 44.1 kHz)
        ├─► BtSink: ESP32-A2DP data callback (Bluedroid's BTC task, 44.1 kHz):
        │     the volume, the equalizer (docs/EQ.md), the sleep timer's fade
        └─► SpeakerSink: pump task ─► M5.Speaker.playRaw (44.1 kHz in and out, mono)
```

ESP8266Audio's ID3 reader walks the whole ID3v2 tag a byte per read. An
MP3 with an embedded picture (two Moon Safari tracks on the test card have
351 KB tags) then took 4 s of CPU on the decode task, above the loop: the
track started 4 s late and the UI froze as long (seen in the stage-2 device
soak). A tag over 16 KB was then skipped, and since gapless playback the
reader is gone altogether: every MP3 is handed to the decoder from its
first audio frame, past its ID3v2 tags (one after another too) and past a
Xing/Info/VBRI header frame, which has no audio (`[audio] ID3 tag of N KB
(a picture?): skipped, not read` for a big one). Its title and artist
aren't needed (the library has them). Those tracks start in 23-30 ms.
`GuardedSource` adds 8 zero bytes after an MP3's end, so libmad decodes
its last frame (it needs `MAD_BUFFER_GUARD` bytes after a frame;
[GAPLESS.md](GAPLESS.md) section 4.3).

libmad's frame and synthesis state (25 KB) is one PSRAM block, allocated
first thing in `Core2AudioBackend::begin()` while the lower 2 MB of the
PSRAM window are free, and lent to one MP3 generator at a time
(`PinnedMp3`, src/audio; `DecoderArena`, lib/core, host-tested in
test_decoder_arena; the generator gives it back when it stops, with its
internal-RAM buffer and stream state (`DecoderParts`, test_decoder_parts),
and the generator before is destroyed before the next is made, so a
gapless join or a seek reuses it the same way). ESP8266Audio
used to malloc it per track: above 0x3FA00000 the same file decoded at
1.7-3.6x realtime instead of 4.7-5.0x, depending on the address and the
image ([RESAMPLER.md](RESAMPLER.md) section 10d). Its input buffer and
stream state (4.1 KB) stay per-track allocations in internal RAM, as
before. Its synthesis loop's code and tables in flash have fixed places
too, for the same reason ([Build notes](#build-notes); RESAMPLER.md
section 10e). The boot log says where the block is (`[audio] MP3 decoder
state: 25056 B pinned at 0x3f808e80, PSRAM, its lower 2 MB`), and so
does every MP3 bench (`b<n>`); a track that can't have it (none at boot)
decodes on ESP8266Audio's own malloc, logged.

The rules that keep it deadlock- and glitch-free:

- **One ring, two consumers, one active at a time.** `PcmRing::setConsumer()`
  hands the right to read to one output; the other reads nothing. Switching
  output is a consumer handover: the decoder never touches M5.Speaker, and
  neither `M5.Speaker.end()` nor ESP32-A2DP's `end()` is ever called.
- **The Bluetooth callback never blocks or logs.** It reads the ring only
  while Bluetooth is the consumer (through its `DeclickReader`), takes what the
  ring has, pads with silence, and only *tries* the ring's mutex (taken for
  real only by `setConsumer()` and `discardAll()`). Its gain stage
  (`GainRamp`) takes new targets through atomic words.
- **Pause happens in the outputs.** They fade the next 64 frames (~1.5 ms)
  out, then play silence without reading, so pause is near-instant and the
  buffered audio waits for resume, which fades back in.
- **What the stats line can say about a stutter.** `[stats]`, every 5 s
  (`printStats()`, app/MainConsole.cpp), carries `underruns=` (reads an
  output had to pad with silence, ~2.9 ms each on Bluetooth) and `breaks=`
  (how many runs of them: how often the audio broke off;
  `AudioShared::noteRead()`). Both are the ring short of audio. The
  speaker held off with the ring full shows in neither (the stutter of
  2026-12-01: "The speaker's own task was under the rule too", below), and
  has its own two since 2026-12-03: `spk_late=`, the buffers M5.Speaker
  released later after the one before than the I2S's DMA holds (46.4 ms;
  they come 23.2 ms apart while nothing holds the speaker's two tasks
  off), since the boot, and `spk_wait=`, the longest such wait since the
  last line (0.0: none timed, as on Bluetooth or paused). A late one is
  the DMA run dry, which plays silence, or within a buffer's length of it:
  every hold-off longer than the DMA covers gives one. Only a full buffer
  queued behind a full one, with no wait for audio between, is timed, so a
  start, a seek, a pause, a track's end and an underrun count nothing here
  (`lib/core/SpeakerPace`, `test_speaker_pace`). Silent test mode is
  counted like any other: the speaker's path runs at volume 0. A list's
  motion logs the same of its own time in its `[ui] scroll:` line
  (`speaker n late of m (x ms apart at most)`). The `[stats] bt` line
  carries `gap=` (the longest wait between two data callbacks of
  a running stream since the last line: a stall of the Bluetooth task,
  whatever its length; healthy is 10-30 ms; `StreamRestart::statGapUs()`),
  `rssi=` (the link's signal against the controller's golden receive range,
  asked of it every 5 s on BtAppT's tick: 0dB in it, -NdB that much below
  it) and `mode=` (the link's power mode; every change is logged as
  `[bt] link mode: ...`, since a sniff while a stream plays would explain a
  stutter). A drop after the SBC encoder shows in none of them: ESP-IDF's
  source keeps 27 frames (~78 ms) in its transmit queue and drops the
  oldest when the link doesn't drain it, silently (the stack is built
  without logging); a weak link shows in `rssi=` alone.
- **Nothing starts, stops or jumps with a click.** Each output reads the ring
  through a `DeclickReader`: audio fades in after any gap; when it breaks off
  (underrun, output switch) the last frame is held and ramped to 0 over 64
  frames; a skip (`discardAll()` bumps the ring's epoch) becomes a 64-frame
  crossfade from that held frame into the new track. At full level it is
  bit-exact. The speaker always queues that fade, because M5.Speaker drops
  straight to 0 when its queue runs dry. Test tones have 5 ms attack/release.
  On Bluetooth the fader runs before the gain stage; both only ever multiply
  by at most 1, so together they never add level. A new or resumed stream
  fades in from silence; the data callback detects that itself
  (`StreamRestart`, host-tested against ESP-IDF's callback sequences):
  ESP-IDF's flush, the first callback, a wait of 1 s or more, or a START of
  ours or a new link followed by a wait of 100 ms or more. A shorter stall
  without a START is only a late callback, and the audio goes on.
- **Track changes don't wait for the outputs.** A skip calls `discardAll()`
  (and resets the converter: nothing of the old track's filter history comes
  out after it). A natural end is a gapless join, below; only the queue's
  real end (or a track the player says nothing follows) drains the ring
  first (`finished()` = end of file, the converter's tail, *and* the ring
  empty).
- **Gapless playback** ([GAPLESS.md](GAPLESS.md)). The player names what
  `advance()` would start next (`IAudioBackend::setNext()`: the entry, a
  token, the token of the track it follows). At a file's end the decode
  task (`GaplessEngine`, lib/core, host-tested in test_gapless and
  test_gapless_player) opens it at once and writes on into the same ring:
  no `discardAll()`, no new generation, no fade; the same rate goes on
  through the same converter state, another rate pushes the tail and
  starts a new stream at the same ring position. MP3s are trimmed by
  their LAME tag (`TrimFeed`: the encoder delay and libmad's 529 samples
  at the start, the padding less 529 at the end; the generator's own
  leading zero frame always). The heard track switches when the outputs
  read past the join (`takeAdvance()`, at the top of the player's
  `update()` and of every action): the queue's entry, Now Playing, the
  position (held at the track's exact end until then), the length, the
  resume point and the sleep timer all follow it. A change to what comes
  next while it is decoded ahead takes it back out of the ring
  (`PcmRing::cutBack()`: a fence and a reading mark, so a read never
  fails) unless the outputs are past the join; then the player sorts it
  out at the advance. The console's `G` shows it all; `G0` is v0.5.0's
  ends.
- **The decoder never blocks inside an output.** `RingOutput::ConsumeSample`
  returns false when the ring is full or the pass's budget (1024 source
  frames, or 1024 ring frames made: a low rate's pass converts no more than
  a 44.1 kHz one's) is spent; the generator keeps that sample and retries it on its
  next `loop()`. With the converter in between, a source frame is taken only
  when the stage has room for everything it can make (`RingFeed`, below).
  The decode task re-checks requests and yields between passes.
- **A track can start part of the way in** (`play()`'s `StartAt`: the
  resume point, below under Library and queue, or a seek: the console's
  `qs`, and Now Playing's seek bar ([SEEK-BAR.md](SEEK-BAR.md));
  [SEEK.md](SEEK.md) is the design and its measurements;
  `lib/core/TrackSeek`, `SeekIndex`, `ResumeAnchor`, host-tested in
  test_track_seek and test_seek_index). The tail rule first: a start in
  the last 5 s, at the end or past it (a file that got shorter) starts at
  0:00 (`trackseek::startMs()`; an unknown length starts where asked),
  by the exact length: an MP3's Xing or VBRI frames x spf less LAME's
  delay and padding, scaled down by the share it holds for a file more
  than 4 KB shorter than its header's byte count, never one frame's
  bitrate. An MP3 then starts by a **plan**: the decoder is handed a
  preroll frame, `TrimFeed::armAt()` drops everything until the
  generator's own state (`PinnedMp3`'s cursor: the file offset of the
  frame each sample comes from) says the landing frame, then the plan's
  skip. The preroll is at least 2 frames back (3 for MPEG-2/2.5) and 1 KB
  before the frame before the landing one, so the landing frame decodes
  bit for bit: its bit reservoir and the IMDCT and filterbank history (a
  cold start on the landing frame itself loses it: libmad drops a frame
  whose reservoir it never saw). The plan comes from the first source
  that gives one: the resume point's anchor, checked against the file
  (its size, the landing frame's header and a hash of its first 32
  bytes, the preroll's header); the **run index** of what this run
  decoded (`SeekIndex`: every 4th frame's byte, first sample and hash,
  two 24 KB PSRAM slots, the heard track and the one decoded ahead), for
  a seek back into it; CBR arithmetic (an Info header, or none, and
  frames that agree on their bitrate: frame k is at the first audio
  frame + floor(k x L), exact to the sample); LAME's TOC inverted (a LAME
  VBR file: point i is the byte share after (floor(i / 100 x pos) + 1) x
  want frames of LAME's bag, in float as LAME computes it, truncated to
  1/256); another encoder's Xing
  TOC, VBRI's, or the average bitrate (by the header, or the length
  `play()` was handed for a VBR file without a header), each an estimate
  then a chain of frame headers read around it (the first frame at or
  after it). A VBR file with nothing to place it by, or no chain there,
  starts at 0:00 (never a start that ends at once: the player would move
  on). All on the trimmed timeline that gapless playback plays (GAPLESS.md
  section 4.6: LAME's delay + 529 samples into the decoded stream); a
  plan's preroll never decodes the Info frame; the end is held and
  trimmed as for any start. A FLAC's rate, length and total samples come
  from its STREAMINFO, past an ID3v2 tag in front of "fLaC" if a tagger
  put one there (libFLAC skips it too). A FLAC seeks through libFLAC
  (`FLAC__stream_decoder_seek_absolute()`: its SEEKTABLE, else a
  bisection on frame headers), by sample: its anchor's, else the
  millisecond's, reached through a subclass (`SeekableFlac`: the decoder
  is AudioGeneratorFLAC's protected member) that also sets the stream's
  format, which the generator would otherwise learn only from a frame of
  its own (the first frame, handed over from the target sample, would be
  read as 8-bit); a seek that fails opens the file again from the top. A
  built-in track only counts from there (the same sound, what is left of
  its length). `positionMs()` is the start plus what was played, so Now
  Playing is right from the first frame; the read-rate length estimate
  adds the start to what it estimates is left. The ring was emptied as for
  any start, so nothing from before the start plays, and the DeclickReader
  fades it in; a rate the converter refuses fails it as it would from the
  top. Accuracy: an anchor, the index of an exact run, a CBR MP3 and a
  FLAC to the sample (the time shown is the sample's); a LAME VBR MP3 by
  its TOC inverted p95 0.74 s, max 1.6 s (27 files on the PC: 1.3 and 2.4 s
  by straight lines), other VBR files about 1% of their length, the time
  shown the time asked. Each start logs `[audio] MP3: starting 1:23.456
  in, of 5:20 (the run's index; exact): byte 2343590, frame 2345678 + 517
  samples` (the preroll's byte, the landing frame's, the skip) or why it
  starts at 0:00, an anchor that isn't the file's `[audio] MP3: the
  resume anchor isn't this file's (the size: 8737445 -> 8737060): by its
  second`, a FLAC `[audio] FLAC: starting 1:23.456 in (libFLAC's seek to
  sample N, N ms)` (75-112 ms, with or without a SEEKTABLE). On the
  device (SEEK.md section 17, the speaker's tap against a PC decode by
  the same libmad): every resume by its anchor and every CBR, run-index
  and FLAC start bit-exact at the sample shown (39 starts); a resume in a
  run that a TOC start began picks up on its very frame and keeps that
  start's shown time; `qs` on *One More Time* by LAME's TOC inverted
  |error| p50 255 ms, p95 465 ms, max 504 ms at 20 points (the old
  straight lines: 515, 1,261, 1,285 ms at the same points); the landing
  frame never lost. Such a start's first audio reaches the ring 75-150 ms
  after the request (a start from the top: ~35 ms): the chain walk's
  reads and the preroll. Before this the device measured FLAC 0 ms, CBR
  MP3 30-50 ms behind (a cold start's lost frame) and a LAME VBR MP3 by
  its TOC -0.29 to +0.35 s of a 3:44 track.
- **Opus** ([OPUS.md](OPUS.md)): an Ogg Opus file is read by our own
  reader (`lib/core/OggPage`, `OggOpus`, host-tested in test_ogg_opus on
  synthetic files, and on real files with the real decoder by
  `tools/opus_check`) driving the libopus that ESP8266Audio bundles
  (`src/audio/OpusGenerator`; its own `AudioGeneratorOpus` is never
  linked). The reader checks every page's CRC, hands the packets over
  split into frames (one decode call a frame), and keeps the track
  sample-exact from the file alone: the pre-skip and the EOS page's trim
  (its `Timeline`), the exact length at the open from the last page (a
  tail scan, or a bisection by serial number for a chained file, whose
  first link plays), a gap after a damaged page sized from the next
  page's granule and filled by the generator (concealment, then silence)
  so the count never slips. A start part of the way in is a plan
  (`planStart()`: a bisection by granule to the last page before the
  target less a preroll of 200 ms for a seek or 600 ms for a resume
  point, the packets before it skipped undecoded, the samples before the
  target dropped: exact, as a FLAC's) and its resume anchor is the FLAC
  model's (`ResumeAnchor::Kind::Opus`, `oggopus::checkAnchor()`, the NVS
  blob's kind 3); the backend plans in `prepare()`
  (`Core2AudioBackend::planOpus()`: the anchor first, then the
  millisecond with the tail rule) and the generator begins by the plan
  (OPUS.md section 9), so `qs`, the seek bar and the boot's resume point
  land on the sample asked and the seek bar shows its knob on an Opus
  track as on an MP3. What an open learns (the headers, g0, the exact
  length, the last page) is kept per path in the backend's open cache
  (`lib/core/OpusOpenCache`, PSRAM, persisted as `/.player/opus.idx`), so
  the next open of the file, a seek's or a boot's, is one read checked
  against the BOS page (OPUS.md section 10). Every Opus track is
  48 kHz, so it goes through the converter's block path
  (`RingFeed::writeBudgeted()`), and joins the next track as a 48 kHz
  track does (one stream to another Opus, the tail then a new stream to a
  44.1 kHz MP3; GAPLESS.md section 4.7). The library lists `.opus` files
  (`LibraryIndex::Format::Opus`; the cache's version went to 3 for them,
  and to 5 when the file-name rules were merged in: "Names" under
  "Library and queue", which read an `.opus` name as the other formats')
  and refuses none at the index: surround files, frames under 10 ms and
  other Ogg codecs are refused at the open, with a note. A decode pass
  ends on time (15 ms,
  with the audio pages read in 8 KB slices), so the UI loop keeps its turn
  on the shared core (OPUS.md gate G6).
- **Requests are generations.** `play()`/`stop()` post a new generation to
  `TransportSync`; the decode task's progress reports for anything older are
  dropped, so a stale "ended" can't skip the track that was just requested.
  Until the decode task takes a play up (`Pending`), `positionMs()` may
  still count the track before: `positionKnown()` says so, and the
  player's prev doesn't read the position then but where that play asked
  to start (a quick second prev goes to the entry before, not to the
  start of the one just asked for; one right after a resume point's start
  at 2:30 restarts it).
- **The ring is always 44.1 kHz.** ESP-IDF's SBC source takes nothing else,
  so every track at another rate is converted on its way in, for both
  outputs ([RESAMPLER.md](RESAMPLER.md)): `RingOutput` wraps `RingFeed`
  (host-tested in test_ring_feed), which runs `RateConverter` (our own Q15
  polyphase and halfband FIRs, host-tested in test_rate_converter) on the
  decode task. 44.1 kHz passes through bit-exact; 8, 11.025, 12, 16,
  22.05, 24, 32 and 48 kHz are converted at either CPU speed; 88.2 and
  96 kHz are off until a 24/96 FLAC has played 10 minutes on the speaker
  without an underrun (`RateConverter::kHiResOn`, set by
  `-DMSTREAM_HIRES_RATES=1`), and then only when the CPU was set to 240 MHz
  at boot (`setCpuMhz()`, the setting, not the clock of the moment);
  anything else fails the track on both outputs, logged as `[audio] 37800
  Hz isn't supported (8-48 kHz, 88.2 and 96 kHz)` (or "is off in this
  build", "needs the 240 MHz CPU speed"), and the player skips it with a
  note that says why ("Skipped ...: 37.8 kHz isn't supported",
  `IAudioBackend::rateRefusal()`). A converted track logs its route at
  the start (`[audio] 48000 Hz -> 44100 Hz (147/160)`). Because the ring
  has one rate, an output switch mid-track can't change the speed (a 48 kHz
  track started on the speaker used to go on 8.8 % slow on Bluetooth), the
  speaker's M5.Speaker no longer interpolates a 48 kHz input, and the
  dancer's taps are always the 44.1 kHz its beat tracker assumes. Everything
  after `RingOutput` counts 44.1 kHz ring frames (positions, durations, the
  decode load, the refill pacing); only the decoders' own seeks (an MP3's
  byte, a FLAC's sample) stay in the source's units, and ring frame n sits
  at exactly n / 44100 s of the source, so positions and resume starts stay
  exact. The ring-full rule: a source frame is taken whole only if the stage
  has room for all it can make (1 frame at 44.1 kHz and above, up to 6 at
  8 kHz), the per-pass budget counts source frames and caps the ring frames
  made, and at the end of a file nothing follows (or another rate does)
  `finish()` pushes the converter's tail, so a track ends with exactly
  ceil(source frames x 44100 / rate) frames. The converter is reset with
  the ring's `discardAll()` at every request (start, skip, seek, stop,
  bench), and never at a gapless join: at the same rate the next track's
  frames go on through the same state, and a cut back to a join restores
  the state saved there (`RingFeed::mark()`/`rewind()`). A built-in track goes through it too, at its own rate (its
  chunk's frames that didn't fit wait for the next pass). A 44.1 kHz frame
  goes straight into the stage, as before the converter; frames at another
  rate are held 32 at a time and converted as a block, on the ESP32 by a
  MAC16 assembly kernel that a self-test at boot checks against the C one,
  bit for bit, with the filter tables copied out of flash while a track at
  another rate plays (7.6 KB, into a PSRAM block pinned beside the
  decoder's state, or into internal RAM with the console's `Ot0`: OPUS.md
  section 8.11; copied when one starts, freed when a request starts a
  44.1 kHz track, never during a chain of gapless joins (a cut's rewind
  may need its rows), read from flash when there's no room; RESAMPLER.md
  section 10c). `RingOutput`
  (3.1 KB) must stay in internal RAM, so it is asserted under 4 KB (a
  `new` of 4,096 B or more goes to PSRAM: malloc's limit is 4,095 B, [Build
  notes](#build-notes)). The console's `R` shows
  the current track's conversion (source frames taken, ring frames made,
  the exact ratio, clamped samples); `Rt` plays the converter's test tracks
  (`tone:1000@48000`, `tone:silence@96000`, ...) on their own, outside the
  queue (`Rf</music/...>` a file, in silent mode; `Rx` stops either); `Rb`
  benches the converter at each rate and checks the MAC16 kernel.
- **The sleep timer's fade is one more stage, after the gain** (`FadeStage`,
  in `AudioShared`, host-tested in test_output_chain; docs/ENERGY.md
  section 3): on Bluetooth after `gain_.process`, on the speaker after the
  tap write and before `playRaw`. One level for both outputs (an output
  switch during a fade carries it), an atomic Q15 target from the loop
  (never above 1.0) and an atomic Q30 level, moved only by the output that
  is the ring's consumer: down at most full scale in 1024 frames, up at
  GainRamp's slow rate (~20 dB/s). `restore()` puts it back to 1.0 at once,
  only while the outputs play silence (a confirmed pause). At 1.0 it is
  bit-exact. It is our gain only: no AVRCP absolute volume is ever sent
  for it.
- **The equalizer is one more stage on Bluetooth, after the gain and before
  the sleep timer's fade** (`EqStage`, in BtSink; [EQ.md](EQ.md); host-tested
  in test_eq and test_output_chain). Five bands in float state-variable
  filters (ESP-DSP's direct form II biquad was -60..-67 dBFS of noise on
  bass), the curve played less its own peak (the precut), so its response
  is at or below 0 dB at every frequency and the stages still never add
  level. Its curve is an atomic word from the loop (Output > Equalizer, the
  console's `Q`; app/EqSettings saves it in NVS `eq`); the callback ramps
  to a new one in ~93 ms with its coefficients moved per frame (no click),
  and restarts with the gain stage. A flat curve is a bypass, bit-exact.
  EqStage.cpp's functions are compiled at -O2 (a pragma; GCC leaves its
  constructor at -Os): at the build's -Os the stage took 42 % more cycles,
  the output bit for bit the same (EQ.md sections 4 and 9).
  After the tap, so the beat tracker hears the music as decoded; not on
  the speaker. The stats line's `eq=` is by the setting: `off`, or its
  share of a core there (`on/no-audio` with no stream).
- **The speaker amp is on only while the speaker is used** (`AmpGate`,
  host-tested in test_output_chain; docs/ENERGY.md item 5). The pump
  switches the NS4168 (AXP192 GPIO2) and M5.Speaker's I2S off
  (`M5.Speaker.end()`: the enable first, then the I2S) 2 s after it last
  queued audio, once every queued buffer is back: paused, stopped, the
  queue's end, or the output moved to Bluetooth. Before the next buffer
  it switches the I2S on (`begin()`; the pump owns M5.Speaker's enable
  callback, so the amp stays off while the port is set up and its pins
  reconfigured), raises the amp's enable 5 ms later on the running
  clock, lets it clock 20 ms of zeros into the amp, then the audio, which
  the DeclickReader fades in (always after such a gap). It saves ~5.3 USB mA (measured), and with the amp off
  no stray buffer can reach the speaker while Bluetooth plays. Each
  switch logs `[speaker] amp on (audio to play)` / `[speaker] amp off: I2S
  stopped, AXP192 GPIO2 low (quiet for 2 s)`.

## Tasks and cores

| Task | Core | Priority | Notes |
|---|---|---|---|
| Bluetooth controller + host (Bluedroid) | 0 | high | ~70 KB internal RAM, claimed at boot |
| A2DP data callback | 0 (Bluedroid's BTC task, BTC_TASK) | high | 128 frames at a time, several per ~30 ms tick; applies the volume ramp and the equalizer (docs/EQ.md: 4.99 % of core 0 at 240 MHz while Loudness streamed for 10 min on its first build, 5.57 % over 4 min on another track since, ~9-10 % for the ~93 ms of a change's ramp; the console's bench `Qb`, on core 1: 4.70 % / 7.83 % at 240 MHz, 7.06 % / 11.70 % at 160; nothing when flat); never blocks or logs. Its 8,192 B stack: 1,528 B used at most through a stream with the equalizer on (the stats line's `btc_stack_free=`, 2026-12-03). ESP-IDF 5.5's A2DP source has no media task of its own: this is the task that also runs the GAP and AVRCP callbacks, which queue their events to BtAppT (below). If BtAppT's queue (20 entries) is full, each such event blocks BTC_TASK, and the audio, for up to 10 ms |
| ESP32-A2DP app task (BtAppT) | 0 | 15 | connection, stream and AVRCP handlers (`PlayerA2dp`); 6 KB stack; blocks 10 s at stack-up; must keep its queue drained (no long work in a handler) |
| decode | 1 | 2 | 16 KB stack in internal RAM (flash reads can't use a PSRAM stack); decodes and converts to 44.1 kHz (the converter, measured with `Rb`: 1.4 M cycles per second of audio for 44.1 kHz's passthrough, the old path, 5 cycles a frame cheaper (an MP3 still measures 0.8 points above the build before the converter, its decoder's loop 2 % slower in the new image: RESAMPLER.md section 10b); 5.8-5.9 % of a core at 240 MHz for 48 kHz, 8.8 % at 160: RESAMPLER.md sections 10 and 10b); after a track start, once 500 ms are buffered, it sleeps after each pass so it refills at most 1.5x realtime (`RefillPacer`, on by default: it halved the UI's stall at every start); at a file's end it opens the next track with the ring still full (a gapless join: no refill from empty at natural ends, GAPLESS.md). Its rests are `ulTaskNotifyTake()`, so a request or a new word (`setNext()`) wakes it |
| speaker pump | 1 | 3 (`SpeakerSink::kPumpPriority`: level with the loop's hold) | three 1024-frame buffers, release-callback handshake; switches the amp and I2S (M5.Speaker end/begin) off 2 s after it last queued audio and on again before the next buffer (`AmpGate`) |
| M5.Speaker | 1 | 4 (`SpeakerSink::kMixerPriority`; M5Unified's default, 2, until 2026-12-03) | mixes to 44.1 kHz mono (its input is always 44.1 kHz now) into the I2S's DMA, 256 frames a write (the DMA holds 8 such buffers, 46 ms, and plays silence when it runs dry); runs only while the amp is on, made anew at each `begin()`. **Above the loop's hold** (3), which a list that moves keeps from one frame to the next while a track plays: at 2 a list flung about held this task off for up to 113 ms, gaps in the sound with the ring full and no underrun counted ("The speaker's own task was under the rule too", below). `main.cpp` stops the build if this task is not above `ui::kHoldPriority`, or the pump is under it |
| the card worker (`card`, app/CardWorker) | 1 | 1 for a cover or a waveform's read (0 while a list moves, and while the Library's search works on its page: `Ui::listMoving()`; "The Library's search" below), the library update's build, a slice of the walk, and while the screen is dark a slice of the tag scan, a compaction and the update's save (a slice drops to 0, and ends after its unit, when a list moves, the search works or the scan's yields apply; a compaction or a save drops to 0 when the screen lights); 0 for the tag scan, compactions and the save while the screen is lit | one step at a time, only the one the loop hands it (app/CardTasks, ScanScheduler: docs/METADATA.md 3.3.4, 3.3.9, 3.8, 3.9): a cover (ui/Thumbs), a waveform's read (app/Waves), a slice of the validation walk (its folders for 18 ms lit, 250 ms dark), a compaction of `tags.bin`, a file of the tag scan a loop source names or a slice of its rest's files, the update step's build of the index and its save of `library.idx` (lib/core LibraryUpdate); made for the first step, gone after 3 s without one; 7.5 KB internal stack while it lives (6 KB until METADATA.md 3.8's device check, the figures here its; 5.4 KB used at most there, a read failing inside the reopen of D; 2.3 KB used at most on the device as the covers' worker; the card's jobs about 3.0 KB on N11's card, 3,140 B least left over 5,190 steps, MEASURED on df92c01 by `gs`; the deepest, ESTIMATED from the image, a compaction's reopen of D under its folders: about 4.0 KB (3,916 B MEASURED on 6c2a928, 2,228 B left), about 5.0 KB with the SD driver's log line on top, about 1.1 KB left before an interrupt's frame, 512 B more than before the 2026-10-09 review's `Container::open()`; the build MEASURED at 5,360 B on 6c2a928, 784 B left, its views' `std::sort` at libstdc++'s depth limit on the records' byte order, about 3.3-3.6 KB since `lib/core/IdSort` bounds the recursion at lg(n/16) + 1 frames, METADATA.md 3.9); reads the card in 4 KB pieces and writes it in 4 KB pieces that end on the file's 4 KB boundaries; covers level with the loop while nothing moves (at 0 they shared what was left with the idle task: 2-2.5x slower), below it the moment a list moves; the tag scan, compactions and the update's save at 0 while the screen is lit, since the SD driver's reads busy-wait the CPU (the walk's slices, and while the screen is dark the scan's slices, a compaction and the save, at 1: above; at 0 the 2026-10-09 run measured a compaction about 1.75x its modelled card time, none having run at 1 there, and the save 2-4.5x its time on the loop at the boot); always below the decoder (below) |
| Arduino loop (UI, console, input) | 1 | 1 | the input layer every pass (touch panel over I2C, the buttons); the UI (the one task that draws): what changed, and a moving list's frames on the panel's scan, one a refresh (71.5 a second; 60 on the frame clock's deadlines where the scan can't be read), each piece under its own short bus hold; **at priority 3 for a list frame's last wait and its hold** (`PanelScan::raise()`: a millisecond or two, then 4 ms at a fling's top speed, 12 at most; above the decoder, level with the speaker's pump, so a decoder pass can't fall on the frame's window or cut its hold; M5.Speaker's task, above it since 2026-12-03, can, for as long as 256 frames take to mix and write: NOT MEASURED by itself), **and from one hold to the next for a list that moves by itself or has a finger on its rows, while a track plays** (asleep for most of it; the row its next frame brings on, its pass and its plan are what runs there, and a pass with a finger at rest is away 3 ms before it ends: "between two holds" and "the whole of its gesture", below; all other rendering stays at 1); on the Dance tab, the beat tracker and the dancer's frames (10/s idle; dancing 30/s at 240 MHz, 24/s below: `DanceRate`); sleeps 1-5 ms every pass (less while a list frame is due), 20 ms while the UI is dark (the screen off, or the glance: `Ui::idleMs`; with no UI, main's own 20 ms), at most 2 ms while Auto DJ's join works; Auto DJ's step (below) |

### The loop's pass

`loop()` (main.cpp) takes these steps every pass, in this order:

1. **Input and the player:** `M5.update()`, the input layer's events,
   the console's bytes, the Bluetooth events and the session, PlayGate,
   the sleep timer, `player.update()` (a natural end, a failure, a heard
   gapless join), the idle power-off, the power settings and a CPU
   speed's restart, **the loop's rule for its own card writes**
   (`loopWrites()`: below), `audio.loop()`, the power lab.
2. **`stepCardGuard()`:** what the SD wrapper's guard found at FatFs's
   remounts (a card pulled and put back, or another put in: METADATA.md
   3.8); the same card: the play log's `remounted()` first. Then
   `Waves::remount()`: the same counter, for the waveform index
   (the root read again, the record dropped), and a read of the root the card
   failed, again when its wait is over (about 2.5 s against a card that doesn't
   answer, ESTIMATED; never while a list moves or behind the update's fence).
3. **`stepAutoDj()`:** Auto DJ's step (`app/AutoDj::step()`,
   [AUTODJ.md](AUTODJ.md)): a remount seen first; a try at opening the
   index, or at reading the root, when the card failed the last one (its 6.6,
   about a second, or 2.5 s, against a card that doesn't answer, ESTIMATED, three
   at most); a slice of the join
   while Auto DJ is on (at most 8 ms of slices and one card read a pass,
   never while a list moves or the card is held); the Driver's pass (a
   new session at a new queue, the tracks that steer, the trigger, and a
   pick appended, or cued at a finished queue, else one slot read ahead);
   a long `D` command's step. A due pick waits while the decoder fills
   its ring from empty after a start or a skip (main.cpp's
   `decoderRefilling()`: until 500 ms are buffered, the track's source
   has ended, or 1.5 s have passed; a pick timed across that refill
   measured the decoder, 108 ms on 2026-10-13). Then main.cpp hands the
   UI what the step had to say (`Ui::autoDjNews()`), and takes the Undo
   toast down when a pick took the listener's undo
   (`Ui::queueUndoDropped()`). It comes
   after the card's guard, so a remount is seen before any read of the
   index, and before the card's step, so a pick due this pass lands
   before the update step can raise its fence in the same pass.
4. **`queueStore.loop()`** (not while the card is held): `queue.txt`, the
   position and the resume point (Library and queue, below). Then
   **`stepPlays()`**: the play log's look at the backend's position for
   the play under way (`app/PlayHistory`, Storage below), and, when the
   loop's rule for its card writes lets it and the
   card isn't held, out of the slot or refusing writes (METADATA.md 3.10),
   a piece of the boot's scan of the log or one play's slot (`Outbox`: a
   play the card failed waits first in line for its next try, 5 s on or at
   the card's remount, and nothing is written behind it meanwhile). The
   listening stats ride on it (`app/ListeningStats`, Storage below): their
   look at each pass first (the update step's safe point, which a boot's
   compaction waits for; Auto DJ's join; a library update asked), a piece
   of the boot's scan waiting a pass while that join is Working, or, before
   its first piece, while an update is asked (its ranges' block and
   overflow chunks are carved only in a pass that may carve). Then, at a
   pass the gate lets through, one thing of the card's
   (`statsglue::turnOf()`): a stats save due first (the records' save at
   24 plays since the last, behind an update's fence until 40; the boot's
   save tried again, its overflow held), else one play's slot, else the
   console's `Hs` once no slot is due, else one of the console's looks
   that read the card (`H`'s card part, `Hd`, `Ht`; never behind an
   update's fence). While the scan holds its blocks a
   library update asked waits in Asked (`LibraryUpdate::Wait::Stats`) and
   Auto DJ's join doesn't begin; while it holds overflow chunks (a fold
   past the 40 records: a full log's, once a card) a track's start waits
   (main.cpp's `OutputHold` holds a start that isn't from Playing, as for
   the headphones; `stepPlayGate()` gives PlayGate `In::statsHold`, which
   starts a wait the stats held alone once they let go, and releases a
   wait for the headphones, begun as ever, only after it). A card that
   goes away mid-scan, which stops the scan there, ends the stats' fold as
   a partial scan's, its blocks given back (`ListeningStats::scanAway()`).
5. A track's learned length, a restart that is due, the `[queue] now at`
   and Repeat One lines, the spike tools, the calibration, the dancer.
6. **`userInterface->loop()`:** the snapshot (`MainUiHost::snapshot()`,
   with Auto DJ's `AutoDj::view()`), the tab bar, the overlays, the page.
7. **`stepCard()`** (not while the card is held): the card worker's loop
   side (`CardTasks::loop()`). Its `UpdateEnv` is what the library update
   step needs from the rest of the firmware (METADATA.md 3.4.2):
   - the safe point's inputs (playing, waiting or a restart asked, what is
     left of the heard track, the seeks);
   - `alsoFreed`, what the step frees besides the index: the queue's
     entries and undo snapshot, a `queue.txt` snapshot write under way
     (`QueueStore::savingBytes()`), Thumbs' pools, Auto DJ's join
     (`AutoDj::fenceBytes()`: 0 while Auto DJ is off) and the Library's
     search's block (`Ui::search().bytes()`: 0 with no search open; the
     fence closes it);
   - `autoDjOwed`: a pick is due but Auto DJ's index still joins or
     reopens (`autodj::decide()`'s `owed`, this pass's: `stepAutoDj()`
     ran before). The step then waits before its fence
     (`LibraryUpdate::Wait::AutoDj`, "Auto DJ's pick" in `gs`) until the
     pick lands. A held Auto DJ (Repeat One, the sleep timer's End of
     queue, its failure pause) never owes one, so it never blocks a step.
   Then the act: `Fence` (`enterFence()`), `Live` (`leaveFence()`) or
   `Deferred`. After it, `Ui::dropSearchPages()`: a Search or results
   page left over a block the memory check gave back takes the Library
   tab to its root. Last, the card worker's toast, if one waits
   (`CardTasks::takeToast()`, shown 3 s).
8. The USB visualizer, the host's queries, a screenshot, the screen's
   step, the `[stats]` line, and the loop's sleep: `Ui::idleMs()` (1-5
   ms, 20 ms dark), at most 2 ms while Auto DJ's join works
   (`kJoinLoopDelayMs`: on 2026-10-13, 20 ms a pass in the dark made a
   join 4.6-7.2 s).

**Auto DJ and the library update step** (METADATA.md 3.4.2, 3.9):

- **The fence.** `enterFence()` calls `AutoDj::beforeFence()` (the DJ
  marks' positions while the queue is there), then, before the old index
  goes, `AutoDj::fence()`: the join's maps released (their bytes were in
  `alsoFreed`; the fence's log line says how many). `leaveFence()` calls
  `AutoDj::live()` after the queue's read-back: the marks carried to the
  new keys, and the join again, on the new track ids, while Auto DJ is on.
  Behind the fence the trigger says "the library update's fence" and
  nothing is picked.
- **The give-back** (`LibraryUpdate::setGiveBack()`, main.cpp's
  `updateGiveBack()`: the Library's search's block, below, then Auto DJ's
  `autoDjGiveBack()`): the join's blocks that fit no smaller free block
  sit at the top of PSRAM's largest free block (`Join::setPlacement()`),
  which the memory check can't see past. When the check fails only
  because the new track table fits no block (not for room, and not after
  `gb!`), the hook releases the join, measures PSRAM again and the check
  runs once more, the join's bytes taken out of `alsoFreed`. Auto DJ
  joins again after the step's Live, or at once when the step defers or
  fails. So Auto DJ never puts a library update off to the next boot
  (logged: `[dj] the library update's memory check: the join given back
  ...`). It gives back the Library's search's block first
  (`Ui::giveSearchBack()`; 188,656 B at 21,889 items, in
  `alsoFreed` too), which the fence would close a moment later: carved
  at the search's way in from the largest free block's low end, it splits
  that block wherever the user is (another tab, the dark). Its pages go
  in that same loop pass, right after the card tasks'
  (`Ui::dropSearchPages()`, the Library tab at its root; logged `[lib]
  the library update's memory check: the search's block given back
  ...`). Then the playlists' blocks (2026-12-08, the playlists' step 2a:
  main.cpp's `playlistsGiveBack()`, `app/PlaylistStore::giveBack()`; the
  list, the playlist a page holds, the playlist picker's item (the
  queue's tracks the name pad was saving, until step 2b), each PSRAM and
  each in `alsoFreed`, the list held for the name pad's life too; since
  step 2c, 2026-12-09, the last Remove's Undo record too, its block of 10
  B a removed row, the one kept past its page), at the
  same check and only then: on a plain `gb` of the same library the check
  passes, and the fence gives them back instead (`resetLibraryTab()`'s
  `leave()` the view's list and a page's playlist, its `closeModal()` the
  name pad's list; a picker it pops, on any tab, its item at the edge;
  and `PlaylistStore::fenced()`, from main.cpp's `enterFence()`, drops
  the Remove's record, `[playlist] the fence: the last remove's Undo
  (0000002a, 30 B) given back`: after the build its ids would be another
  index's anyway).
  Their UI goes in the same pass, `Ui::dropSearchPages()`: since step 2b
  (2026-12-09) it first pops a picker left without its item
  (`dropPlaylistPick()`: a pad over it closed by `back()`, the news
  taken, the page under entered anew; `[ui] playlists: the picker closed:
  the library update's memory check took its item back`), before the
  news pass, which would otherwise read the folder for a picker about to
  go; then it takes the store's news (`playlistsNewsPass()`, the UI's
  Library section: "The store's news"), so a Playlists view, a playlist's
  page or a picker that showed a block reads again before the next
  pass's input. (Step 2a closed a name pad left without its tracks there,
  `dropNamePadStash()`: the pad holds no stash since 2b, the picker
  does.) Logged after the store's own line (`[playlist] the library
  update's memory check: N B given back (the list, a playlist, the
  picker's item, the last remove's Undo)`): `[lib] the library update's memory check: the
  playlists' blocks given back (N B): PSRAM's largest free block A B ->
  B B`. The console's `Yg` runs the same function, then the UI's hook,
  so a trial reaches the path a plain `gb` never does.

**One rule for the loop's own card writes** (2026-11-27). The loop task
writes to the card itself in three places: a play's slot and the listening
stats' saves (`app/PlayHistory`), the queue's file (`app/QueueStore`), and
the Opus open cache (`Core2AudioBackend::saveOpusCache()`). A write holds
the loop for as long as the card takes, and the loop draws a moving list's
frames and answers the finger; the card's other reader is the decoder. So
one gate (lib/core `PlayLog`'s `WriteGate`, which was the play log's own)
is asked once a pass (main.cpp's `loopWrites()`, after the player's update
so a join is taken first) and its word handed to all three:

| Its word | Until | The play log, the stats | The queue's file | The Opus cache |
|---|---|---|---|---|
| a start | 2 s after a start or a join; a seek's start taken up | waits | waits, until the file is 30 s behind | waits |
| the gapless window | the heard track's last 5 s, the decoder at its end | waits | the same | waits |
| the ring | playing, the ring under half | waits | the same | waits |
| an underrun | 5 s after one | waits | the same | waits |
| a list moving | it rests, or the Library's search's work ends (`Ui::listMoving()`: the page's `animating()`) | waits | waits, however long | waits |
| a finger down | it lifts, or has rested still 15 s (`Input::touching()`) | waits | waits, however long | waits |

The queue's file alone has a limit on the audio's reasons
(`QueueSaver::Hold::Audio`): a run of tracks shorter than those moments
(7 s) never leaves them, and the file must not wait for its end (the soak
that gave it its 30 s rule, Library and queue below; host-tested with every
pass held: a write at most every 37.4 s). A list or a finger holds it
however long: a hand comes off the glass (the search's work ends with the
keys it was given). A write under way stops between two passes, its
temporary file open, and goes on at the pass that lets it. The position
and the resume point are NVS's and wait for nothing (1-2 ms each);
`flushNow()` (a power-off, the library update's fence, the guard's
restart) takes no hold.

Until then only the play log waited. `queue.txt` was written 2 s after an
edit and the Opus cache 3 s after an open, whatever the list did: add an
album, scroll on, and the write landed in the scroll. MEASURED on the
owner's Core2 (its 39-track queue, an album of 4 added from the console,
then two flings of the Artists list, nothing playing; a timer round
`queueStore.loop()` in both builds, not kept): the save is two passes, 4-9
ms (the temporary file opened, its lines) and 24-41 ms (the rest, its close
and the rename). On main they came 2.0 s after the add, in the fling, whose
frames were 31.0 ms apart at most (2 of 289 late); with the rule they came
53 ms after the list rested, 6.5 s after the add, and the fling's frames
were 15.4 ms apart at most, none of 286 late. Under a finger held 5 s on
the Library's header: on main 2.0 s after the add, the finger down; with
the rule at its lift. `q` says what holds a write (`file generation N (to
write: held while a list moves or a finger is down)`). Not checked on the
device: the audio's reasons for the queue's file (the gate is the one the
play log's device rounds ran: METADATA.md, LISTENING-STATS.md) and the
Opus cache's save (no Opus track was played).

The playlists' one write (2026-12-08, the playlists' step 2a: a new
playlist, at the name pad's Save or the console's `Yn` and `Ye`) is not
behind the gate: the listener tapped Save and waits on it, so it is
written there and then (its tmp in 4 KB pieces, synced, renamed), in a
start, the gapless window or a ring under half alike. Its reads (the
Playlists view's listing, a page's file, the view tile's count) are at
the listener's acts too, each synchronous. The owner's call 18 of the
step's plan: so they stay until the device's trial measures them at the
caps with music playing (ESTIMATED: a 5,000-track Save about 0.4 s of
writes, a 5,000-line page about 0.5 s, a listing of 200 playlists 0.4-1
s: "Playlists" in Library and queue), pacing in a later step if it hears
or logs a cost. *Since 2026-12-09* (the playlists' step 2b) the
playlists write in two more places, each a rewrite of its file at the
listener's tap, outside the gate the same way: an add (the playlist
picker's pick, the console's `Ya`; its name pad's Save is the new
playlist above, made with the picker's item) and its Undo (the toast's,
the console's `Yu`). Call 18 of 2b's plan keeps them there until the
device's trial measures them with music
playing (ESTIMATED: about 0.07-0.14 s into a playlist of 50 lines,
0.15-0.25 s into 500, about 1.1 s into one near 5,000, its file read
twice and written once; an Undo near the cap about 0.8 s); a single-pass
add is the lever if one is heard. The toasts that follow them count
their time from after the card work (`Ui::playlistToast()`, the add's
Undo's answer), so a slow add never shortens its Undo's 4 s. *Since
2026-12-09* (the playlists' step 2c) every edit is written there too, at
its tap, that step's decision D1: a page's Remove and each
▲ / ▼, a rename at the name pad's Save, a delete at its dialog's Delete,
and the Undo of any change (the toast's, `Yu`), each synchronous and
outside the gate (ESTIMATED: an edit about 0.06-0.12 s at 50 lines,
mostly `tagstore::replace()`'s fixed part, 0.12-0.2 s at 500, about
0.85-1.0 s near 5,000, its file read once and written once; a delete
and its Undo a rename and a few card questions). Nothing is ever held
unsaved, so the fence, `g0` and the orderly end have nothing of the
playlists to flush. Moves held in RAM and written once the taps rest
are the lever if the trial hears the stall near the cap (designed, not
built: a dirty state, six places that would flush it, and up to 0.6 s
of moves a power cut could lose). Their toasts count from after the
card work too.

### The loop task's stack

Arduino's `loopTask` has 8 KB of internal RAM
(`CONFIG_ARDUINO_LOOP_STACK_SIZE`) for `setup()`, `loop()` and every
console command, and an overflow is a panic: "Stack canary watchpoint
triggered (loopTask)" (the IDF watches the stack's last 32 B). A read of
the card takes about 2 KB of it on its own: the VFS (`vfs_fat_stat` 336 B,
and its path's `snprintf`, printf's 800 B frame), FatFs (`f_open` and
`f_stat` 624 B each: the 512 B long-name buffer,
`CONFIG_FATFS_LFN_STACK`), then the sector cache and the SD driver (about
0.8 KB). The SD driver's log line after a card error adds about 1.6 KB
(printf again). So a console command keeps anything bigger than a few
hundred bytes in PSRAM (app/TagConsole's `Work`).

- **The boot goes deepest:** the library's compaction in `setup()` left
  2,008 B unused on N11's 20k card (MEASURED, df92c01; 6,064 B used
  ESTIMATED then, below, against 6,184 B MEASURED). Its deepest read is
  D's header, reopened under the compaction's folders
  (`TagStore::compact()` 944 B, its pass 688 B, `emitFolder()` 400 B,
  `FolderCursor::begin()` 352 B, `cardcontract::Container::open()`, then
  FatFs and the SD driver): with the SD driver's log line on top (a card
  error just then) it came to about 7.0-7.1 KB, about 1.1 KB left before
  an interrupt's frame, under the 1,536 B line below (the 2026-10-09
  review). `Container::open()`'s frame is 160 B now (672 B: one 64 B
  buffer for its header, CRC and directory reads, and the types seen
  read again instead of a table of 64), which every reader of the
  records shares: the boot ESTIMATED 5,552 B (512 B less), about 6.5-6.6
  KB with the log line on top (about 1.5-1.7 KB left; L-steps: a reading
  under 1,536 B after an SD driver line during a boot is a finding, not a
  failure, METADATA.md 6.3.1).
- **A boot that builds the index** (the build-at-boot marker, a missing
  or v6 `library.idx`) sorts its views on this stack too: with
  `std::sort` on the records' byte order about 6.2 KB used (ESTIMATED from
  the card worker's 5.36 KB MEASURED build, 2026-10-09), near the 1,536 B
  line; with `lib/core/IdSort` about 4.4 KB (METADATA.md 3.9).
- **`gs` overflowed it** on that card (df92c01): `mptg::check()` put its
  3.9 KB `Walker` on the stack, under `TagConsole::status()`'s 1.2 KB frame
  (two records found), over the card's reads. The Walker, the records
  found, `gt`'s path and title and `gl`'s names and paths are PSRAM now.
- **Each command's own depth** (app/LoopStack): the console paints the
  stack under itself with FreeRTOS's fill byte again before each command
  (FreeRTOS's low-water mark is the lowest since the task started, which
  the boot already set), and after each command ended with Enter, and
  after `l`, `s` and `L`, prints `[console] gs: the loop task's stack: N B
  never used during it (of 8 KB; M B the lowest since the boot)`. Under
  1,536 B (`loopstack::kMinLeft`: an interrupt's frame, or a card error's
  log line, on top) the line says LOW, after any command. `ui` prints the
  lowest since the boot. `gs` reads the card's records a piece a loop
  pass (since 2026-10-14: `TagConsole::loop()` under `Spike::loop()`, about
  10 ms of `lib/core/TagCheck` a pass; it held the loop 12.4 s in one go
  on a 19,412-track card, and takes 32 s there with the screen lit, 60 s
  dark, paused, 52-54 s and 72-75 s while 1-second tracks play, MEASURED
  the same day): each piece is painted and read on its own, and
  its line comes after its last line, the least left over the command and
  its pieces (`loopstack::holdLine()`). A piece runs under `loop()`'s and
  the spike's frames instead of the console's, so the table's `gs` row
  (the reads under the console's frames, before) stays its worst case.
- **The card's guard reopens the records on the loop**, outside the
  console (main.cpp's `stepCardGuard()`, inlined in `loop()`: the same
  card back after FatFs mounted it again, nothing under way):
  `TagStore::open()` and `CardTasks::begin()`, ESTIMATED 3,024 B used at
  worst (the task's top and `loop()`'s 608 B frame, then
  `TagStore::open()`'s 2,240 B through `cardcontract::Container::open()`'s
  160 B frame and a read of the card; 3,472 B before the 2026-10-09
  review), 4,576 B with the SD driver's log line on top: under `loop()`'s
  own worst (about 4.9 KB, the power probe's CSV) and the boot's. It
  prints no `[console]` line; `ui`'s lowest since the boot shows it
  (METADATA.md 6.3.1, L1).
- **The listening stats save on the loop** (Storage below;
  [LISTENING-STATS.md](LISTENING-STATS.md) 11), their writer, its plan,
  the merge's row readers and its buffers in PSRAM (`statsfile::kWorkBytes`,
  11,456 B, carved for each read and save), never on this stack.
  `-fstack-usage`'s sums with the core2 build's flags (MEASURED-HOST,
  FatFs's own frames not counted; S1's rework, R5): the records' save,
  once each 24 plays (`PlayHistory::loop` → `ListeningStats::runSave` →
  `statsglue::Glue::saveNow` → `recordsSave` → `commit` →
  `statsfile::Store::save` → `replace` → `toTwin` → `FatFs::rename`),
  1,488 B (its sort of the records, a heap sort, 1,136 B; its merge's
  read of `stats.bin`, 1,056 B), and a boot overflow's try the same; a
  rotation's save under a play's write (`PlayHistory::loop` →
  `Outbox::writeOne` → `append`, `put`, `place` → `rotate` →
  `Glue::save` → `commit` → `Store::save` → `replace` → `toTwin` →
  `rename`) 2,464 B, under the rotation's own deepest (its `onOp` printf,
  about 2,592 B), and 2,736 B in the orderly end's flush; the boot's save
  1,696 B; `Hs` 1,456 B; a remount's read of `stats.bin`, at the boot's
  scan's next piece (`loop` → `mayScan` → `Glue::reserve` → `settle` →
  `readNow` → `Store::read` → `promoteHeld` → `replace` → `toTwin` →
  `rename`), 1,568 B; the console's looks that read the card, in `Hs`'s
  turn since the plan's internal-RAM review (`PlayHistory::loop` →
  `ListeningStats::runLook` → `printDays` → `Glue::lookDays` →
  `lookRows` → `FatFs::openRead`), `Hd`'s open 1,296 B, its line about
  2,096 B with printf's own; `Ht`'s open 1,248 B; `H`'s card part's open 848 B (each look's lines, printf's own with them, under `Hd`'s).
  From `loop()`'s own 592 B the records' save is
  2,080 B and a rotation's 3,056 B. A save's `[listen]` line runs printf
  (about 1,392 B: `_svfprintf_r` 800 B, the ms's `_dtoa_r` 160 B): the
  records' 2,000 B and the boot's 2,208 B from `PlayHistory::loop`, under
  their saves; a rotation's is owed to the next pass
  (`ListeningStats::owedLine()`, 1,856 B), since under its save it was
  the deepest of all (about 2,976 B: the rework review). A tmp an earlier save holds is
  promoted in a call of its own (`Store::promote()`), never under the
  save's frame, and the records sort by a heap sort, not `std::sort`,
  whose introsort recursed up to about 2 KB more under `Store::save`.
  Read on the device as a bound (the lowest since the boot, unchanged
  across each save): 3,700 B across the move's two records' saves (the
  plan's run M), 3,508 B across B1's M2 save (225 ms), 3,708 B through
  a full log's boot save and B2's 17 failed records' tries, all over the
  house's lowest, 2,548 B left under a held boot with DO low
  (METADATA.md 3.8). S1 as first built's boot save left 3,700 B unused
  (round 1's run K). The rotation's save read 3,708 B at every stop of
  the plan's K (two rotation saves, 2026-11-19); DO low is not read yet.
- **The playlists read and write on the loop** (2026-12-08, the
  playlists' step 2a; 2026-12-09, step 2b's add, its Undo and the
  playlist picker, and step 2c's edits, rename, delete and the Undo of
  every change; "Playlists" in Library and queue), mostly under
  `Ui::route` from a tap, under no console command (the console's `Y`,
  `Yn`, `Ye`, `Ya`, `Yx`, `Ym`, `Yr`, `Yd`, `Yu` and `uiY...` print
  their own `[console]` stack line). Every line, chunk and path of a read
  or a write, and a write's 4 KB gather buffer, are a PSRAM
  `playlist::Work` (4,866 B) made for each call, the folder's `FF_DIR`
  and `FILINFO` too (the store's `FatDir`); an add's table of the new
  tracks (8 B a track, filled for those with a path, and a bit a track:
  40,625 B at 5,000) is a PSRAM block of the add's own, and so are an
  edit's new order (2 B a row), the new file's doc and a Remove's Undo
  rows (a rewrite trims the name into the `Work`'s idle path buffer);
  the listing sorts its entries, and the picker's order, by a heap sort
  (`std::make_heap`, `std::sort_heap`: loops, never `std::sort`'s
  introsort, as the stats' records), and so does an add its table. The
  texts are formatted in `noinline` frames of their own, never under the
  card work they report (the page under or opened then reads the card
  under the Save's, the pick's and the delete's frames: the table's rows
  below): a Save's toast after the create has returned
  (`Ui::playlistSaved()`, 304 B with its `char t[128]`, 272 B in 2a:
  "Added n of m to"'s three arguments; the name's in
  `Ui::savePlaylistName()`, 144 B, the default's in `defaultNameOf()`),
  an add's after the add has returned and the picker gone
  (`Ui::playlistAdded()`, 304 B; `Ui::playlistPicked()`, 160 B, holds
  the add's 120 B `playlist::Added`, which `PlaylistStore::add()`, 128
  B (192 in 2b), builds in place and `MainUiHost::playlistAdd()`, 32 B,
  passes on without a copy), the picker's line (128 B) in
  `Ui::pickPlaylist()` (192 B), Now Playing's `addToPlaylist()` (160 B,
  the title) and `QueuePage::onSheet()` (176 B, 32 in 2a), each run in
  the sheet's answer, before `Ui::route()` pushes the picker
  (`pickDue_`): the listing never runs under them. Step 2c's the same
  way: an edit's answer and its toast in `Ui::editAnswered()` (224 B,
  "Removed 3 tracks" in its `char t[128]`), once `Ui::editRemove()` or
  `editMove()` (96 B each) has the store's answer and, when the file
  changed or a write may have, has had the page read it again (the news
  pass); a rename's in `Ui::playlistRenamed()` (192 B), after
  `renameFromPad()` (160 B, the typed name); a delete's in
  `playlistDeletedToast()` (208 B), after `deletePlaylist()` (96 B) has
  had the delete and the Playlists view's listing; the delete dialog's
  title and body (96 and 256 B) in `Ui::askDeletePlaylist()` (512 B),
  which asks the card nothing; the Undo's helpers (`undoKindOf()`,
  `madeOf()`, `deleteKept()`, `dropGonePages()`, 48 B each) beside the
  store's call, never under it (`Ui::undoPlaylistAdd()` 64 B, 48 in 2b);
  the store's lines (`logRemoved()` 352 B, `logMoved()` 272,
  `logRenamed()` 224, `logNotEdited()` and `logUndone()` 160) and the
  record it keeps (`PlaylistStore::setUndo()`, 208 B) after the write.
  `playlistfiles::add()` (432 B), `undoAdd()` (352 B) and `rewrite()`
  (464 B) keep one `playlist::Header`, its old numbers in locals;
  `undoRemove()` is 368 B, `trash()` and `untrash()` 256 B,
  `io::settleTrash()` 112 B (the `.del`'s path off its callers' frames).
  The console's `Y` prints its lines from frames of their own after the
  listing (`logListing()` 224 B, `PlaylistStore::logHeld()` 320 B, 336
  in 2b), so the store's `command()` is 128 B (256 B in 2a; 464 B while
  2b's lines sat in it), its edit forms parsed in `editCommand()` (144
  B). What can't move: FatFs's own frames (`FatFs::rename`'s two 300 B
  paths, `FatFile::openRead`'s one, `f_open`'s long-name buffer) and the
  SD driver's. `-fstack-usage`'s sums from the loop task's top
  (MEASURED-HOST: each frame from the core2 build's `.su` files, 2c's
  tree at its gate, 2026-12-09, matching the ELF's `entry` wherever the
  disassembly shows one; the review's later code changed none of these
  frames, and its new helpers, `dropGonePages()`, `madeOf()`,
  `playlistedit::revealAfterMove()` 64 B and `tickedMoved()` 32 B, sit
  beside the card work, not under it; ESTIMATED: FatFs's and the SD
  driver's at the figures above, `f_open` 624 B (`f_unlink` as it), the
  sector cache and the SD driver 800 B, `f_rename` 704 B as `f_open`'s
  with a second `DIR` and its 32 B entry buffer; `loop()` 656 B with
  `handleInput()` inlined, main's too; the console's two `std::function`
  thunks, which the `.su` files can't tell apart, from the ELF's
  `entry`: 224 B for `Y`, 48 B for `ui`). A listing's deepest tail is
  now its purge's (`playlistfiles::list` 528 B → `tagstore::retire` →
  `toTwin` → `FatFs::rename` → `f_rename`; Library and queue's "Playlists",
  the listing), 16 B deeper than `settle()`'s, so every row that lists
  ends in `f_rename`, not `f_open` (1,504 B of it ESTIMATED, 1,424 in
  2b):

  | Chain | Used | Of it ESTIMATED | Left of 6,656 |
  |---|---|---|---|
  | The name pad's Save from the playlist picker, then the Playlists view under it listing again: `Ui::savePlaylistName` (144 B) → `playlistSaved` (304 B) → `back` → `showTop` (144 B) → `LibraryPage::enter` → `listPlaylists` → `PlaylistStore::list` → `listNow` → `playlistfiles::list` (528 B) → its purge: `tagstore::retire` → `toTwin` (144 B) → `FatFs::rename` (640 B) → `f_rename` | **4,896 B** (the deepest; 4,864) | 1,504 | 1,760 |
  | The delete dialog's Delete, then `back()` and the Playlists view listing (and purging): `Ui::route` → `answerDialog` → `LibraryPage::onDialog` → `Ui::editDialogAnswer` (112 B) → `deletePlaylist` (96 B) → `back` → `showTop` → ... the same | 4,720 B (step 2c's deepest by touch) | 1,504 | 1,936 |
  | The rename pad's Save with no list held (the memory check took the pad's back): `savePlaylistName` → `renameFromPad` (160 B) → `MainUiHost::playlistRename` → `PlaylistStore::rename` (224 B) → `listNow` → ... the same | 4,640 B | 1,504 | 2,016 |
  | A pick, then the Playlists view under the picker listing again: `Ui::playlistPicked` (160 B) → `back` → `showTop` → ... the same | 4,608 B (4,576) | 1,504 | 2,048 |
  | The rename pad's Save: `renameFromPad` → `PlaylistStore::rename` → `playlistfiles::rewrite` (464 B) → `io::settleTrash` (112 B: a cut rename's `.del` beside the file) → `retire` → `toTwin` → `rename` → `f_rename`; through its swap (`swapIn` → `tagstore::replace` → `toTwin` → `rename`), 4,512 B | 4,560 B | 1,504 | 2,096 |
  | The Playlists tile: `Ui::onTile` (224 B, its faces) → `pickView` → `switchSegment` → `listPlaylists` → ... the same | 4,528 B (4,496; 2a's deepest: 4,432 at 12e940e) | 1,504 | 2,128 |
  | The picker's ✕, the view under it listing again; the same depth, the Undo of the picker's New with that playlist's page shown: `Ui::undoPlaylistAdd` (64 B) → `back` → `showTop` → ... the same | 4,512 B (the ✕: 4,480) | 1,504 | 2,144 |
  | The picker's way in, a sheet's answer: `Ui::route` → `openPlaylistPick` (48 B) → `push` → `showTop` → `LibraryPage::enter` → ... the same | 4,496 B (4,464) | 1,504 | 2,160 |
  | Rename…, the pad listing at its open: `LibraryPage::onSheet` → `Ui::editSheetAnswer` → `openRenamePad` (112 B) → `openNamePad` (96 B) → `playlistsList` → ... the same | 4,464 B | 1,504 | 2,192 |
  | A Save with no list held: `Ui::savePlaylistName` → `MainUiHost::playlistCreate` → `PlaylistStore::create` → `listNow` → ... the same | 4,432 B (4,400; 4,336 in 2a) | 1,504 | 2,224 |
  | A pick with no list held, the add's own listing: `playlistPicked` → `MainUiHost::playlistAdd` → `PlaylistStore::add` (128 B) → `listNow` → ... the same | 4,400 B (4,432) | 1,504 | 2,256 |
  | Remove at the bar: `LibraryPage::onEvent` → `Ui::editBarEvent` (32 B) → `editRemove` (96 B) → `MainUiHost::playlistRemove` → `PlaylistStore::remove` (144 B) → `playlistfiles::rewrite` (464 B) → `io::settleTrash` → `retire` → `toTwin` → `rename` → `f_rename`; through its swap, or its swap settled at once, 4,320 B | 4,368 B | 1,504 | 2,288 |
  | An Undo's news over a Playlists view or the picker: `Ui::undoPlaylistAdd` (64 B) → `playlistsNewsPass` → `enter` → ... the same | 4,368 B (4,320) | 1,504 | 2,288 |
  | ▲ or ▼ at the bar: `editBarEvent` → `editMove` (96 B) → `PlaylistStore::move` (112 B) → `rewrite` → ... as Remove's; through its swap, 4,288 B | 4,336 B | 1,504 | 2,320 |
  | A pick's write: `playlistPicked` → `MainUiHost::playlistAdd` → `PlaylistStore::add` → `playlistfiles::add` (432 B) → `io::settleTrash` → `retire` → `toTwin` → `rename` → `f_rename`; its swap (`swapIn` (80 B) → `tagstore::replace` → `toTwin` → `FatFs::rename` → `f_rename`; or a swap that failed, settled at once: `settle` → `collectTwinsOf` → ... → `f_open`, or → `toTwin` → `rename`), 4,240 B | 4,288 B (2b's swap: 4,304) | 1,504 | 2,368 |
  | A change's Undo, its write: `undoPlaylistAdd` → `MainUiHost::playlistUndo` → `PlaylistStore::undo` (64 B) → `playlistfiles::undoChange` (32 B) → a Remove's `undoRemove` (368 B) → `io::settleTrash` → `retire` → `toTwin` → `rename` → `f_rename` (through its swap, 4,048 B); an add's or a rename's `undoAdd` (352 B), 4,080 B (through its swap 4,032; 2b's 4,000 went through `PlaylistStore::undoAdd`, 80 B, now gone) | 4,096 B | 1,504 | 2,560 |
  | The delete itself: `Ui::deletePlaylist` → `MainUiHost::playlistDelete` → `PlaylistStore::erase` (48 B) → `playlistfiles::trash` (256 B) → `tagstore::retire` (a stale `.del`, or a rename cut half way; a leftover tmp's `prepareTmp`, 64 B, the same way, 4,016 B) → `toTwin` → `rename` → `f_rename`; the rename aside alone, 3,808 B | 4,032 B | 1,504 | 2,624 |
  | A Save's rename: ... `playlistfiles::create` (384 B) → `tagstore::replace` → `FatFs::rename` (640 B) → `f_rename` | 4,000 B (3,984; 4,144 through `toTwin`, 4,128, which a new file never takes; an add's, an edit's or an Undo's swap takes it whenever the old file shares a twin's chain: the rows above) | 1,504 | 2,656 |
  | New playlist's Save, then its page: `savePlaylistName` → `playlistSaved` → `showLibrary` → `showTop` → `LibraryPage::enter` → `openPlaylist` → `PlaylistStore::open` → `playlistfiles::load` (224 B) → `FatFile::openRead` → `f_open` | 3,984 B | 1,424 | 2,672 |
  | The Undo of the picker's New: `undoChange` → `unmake` (96 B; its check, `asMade` 288 B, beside it: 3,472 B) → `trash` → `retire` → `toTwin` → `rename` → `f_rename`; of a delete, `untrash` (256 B) → `retire` (its rename back cut half way) → ..., 3,872 B (the plain rename back 3,648) | 3,968 B | 1,504 | 2,688 |
  | A playlist's page from its row: `LibraryPage::onEvent` → ... → `onTap` → `Ui::push` → `showTop` (144 B) → `enter` → ... → `load` → `f_open` (its lines' reads, `readDoc` 208 B: 3,168 B, 3,152 in 2b) | 3,824 B | 1,424 | 2,832 |
  | An edit that found the file changed, or whose write failed: the page reads it again before the answer, `editRemove` → `playlistsNewsPass` → `LibraryPage::enter` → `openPlaylist` → `PlaylistStore::open` → `load` → `f_open` (under the rename pad, from `renameFromPad`, 3,680 B; a failed delete's, 3,648) | 3,568 B | 1,424 | 3,088 |
  | An Undo's news over a playlist's page: `undoPlaylistAdd` → `playlistsNewsPass` → `enter` → `openPlaylist` → ... → `f_open` | 3,440 B | 1,424 | 3,216 |
  | A Playlists row's + Playlist…, its file read for the act: `LibraryTabPage::onSheet` → `LibraryPage::onRowAction` → `actPlaylist` → `PlaylistStore::open` → `load` → `f_open` (then, beside it, `LibraryTabPage::act` 704 B → `Ui::pickPlaylist` → the stash: 2,416 B, no card under it) | 3,424 B | 1,424 | 3,232 |
  | The delete dialog's open, no card under it: `LibraryPage::onSheet` → `Ui::editSheetAnswer` → `askDeletePlaylist` (512 B) → `openDialog` → `Dialog::render` (368 B) → `Fonts::draw` → `drawOn` (304 B) → `drawFast` (752 B; lgfx's frames under it not counted) | 3,280 B | 0 | 3,376 |
  | A rename's answer and toast, no card under it: `renameFromPad` → `playlistRenamed` (192 B) → `playlistToast` → `Toast::show` → the text's draw, as above (Remove's, from `editAnswered`, 2,768 B; Deleted's 2,832; the Edit pill's bar, `beginPlaylistEdit` → `drawEditBar` → `editbar::drawRemove` (144 B), 2,512; the More sheet's open 2,640) | 2,848 B | 0 | 3,808 |

  (In brackets, 2b's figure where it moved, its tree after its review:
  `playlistfiles::list` 512 B to 528, `create` 368 to 384, `readDoc`
  192 to 208 and `PlaylistStore::add` 192 to 128, and the purge's tail
  16 B deeper than `settle()`'s. 2a's figures at 12e940e, where
  given: the listing's frames grew in 2b, `playlistfiles::list` 480 B to
  512 with the picker's order and the twins' count, and `listNow`,
  `PlaylistStore::list` and `create` 16 B each, to 128, 80 and 128 B;
  2a's row for the Queue's More... > Save as a playlist..., the name
  pad's listing under `QueuePage::onSheet`, 4,224 B, went in 2b: that
  answer stashes and returns, and the picker's way in above lists.) The
  console's: `Y` 4,208 B (its listing; 4,176), `Y<8 hex>` 3,568, `Ye`
  4,048 (4,032), `Ya<8 hex>` 4,096 B (its `.del` guard; its swap 4,048,
  4,112 in 2b; 4,208 with no list held, the add's listing, 4,240), `Yx`
  4,416 (its `.del` guard; its swap 4,368; 3,504 reading a playlist no
  page holds), `Ym` 4,384 (its `.del` guard; its swap 4,336), `Yr` 4,576 (its listing; its `.del`
  guard 4,496; 3,616 reading the playlist), `Yd` 4,000, `Yu` 4,128 (a
  Remove's Undo, its `.del` guard; 4,064 an add's through its swap,
  4,048 in 2b; 4,000 the picker's New's), `Yg` with a picker up 4,512
  (4,480: the picker popped, the view under listing; in the memory
  check's own pass, `loop()` → `Ui::dropSearchPages()` →
  `dropPlaylistPick()` → ..., 4,144, 4,112), `uiYp<8 hex>` 4,192
  (4,256), `uiYq` 4,480 (4,448; 4,464 over an open picker when its stash
  fails: the picker popped, the page under listing, 4,432), `uiYt` 4,448
  (4,416; 4,784 the same way, 4,752: the console's deepest), `uiYu`
  4,464 (the Undo of the picker's New over its page, `back()` and the
  listing; a Remove's Undo 4,048; an add's through its swap 3,984,
  3,952 in 2b), `uiYer` 4,240 (its `.del` guard), `uiYemd1` 4,688 (the
  delete, then the view listing), `uiYemr` 4,400, `uiYs` over the rename
  pad 4,544. Now Playing's Add to playlist… stashes with no card under it
  (1,696 B), the picker's listing after the answer as above. The five
  biggest frames of the deepest: the SD driver 800 B, `f_rename` 704,
  `loop()` 656, `FatFs::rename` 640, `playlistfiles::list` 528. With the
  SD driver's log line on top (about 1.6 KB) it comes to about 6.5 KB,
  1.7 KB of the 8 KB left (2a's deepest: about 6.0 KB, 2.2 KB left). Not
  yet read on the device: the by-hand Saves, page opens and the view's
  way in (2a), the picks, Undos and the picker's ways in (2b), the
  edits, renames, deletes and their Undos (2c) show in `ui`'s lowest
  since the boot, read after them.
- **ESTIMATED worst cases**, bytes used from the stack's top (from the
  image: each function's `entry` frame, its calls and long calls, the
  VFS's, FatFs's disk and the console's function pointers by hand, the
  coprocessor save area on top; the boot's 6,064 B against the 6,184 B
  measured says how close this comes). "Before" is 079d047 (the same
  console as the device's df92c01), with 610df5a's tool; "after" is this
  code (the 2026-10-09 review's fixes on c465f15) with the review's
  corrections to the tool: the tag scanner's reads (its `Source` and its
  byte readers, virtual calls the tool had left unresolved and so
  uncounted) and every function a by-hand prefix names, not only a
  unique one. So "before" is low for `gt`, and 610df5a's "after" (gs and
  gt about 4.6 KB) was low for `gt`: about 5.1 KB when the tag scanner
  reads inside an ID3v2 or APE tag (a cover before the text frames, a
  tag over its 4 KB buffer); the probes' plain files read about 4.2 KB.
  "A card error's log line" counts the SD driver's `log_w()` on top of the
  deepest read (printf's 800 B frame again), and everything under it:

  | Command | Before | Before, a card error's log line | After | After, a card error's log line |
  |---|---|---|---|---|
  | `gs` | 8,608 (over: the panic) | 10,224 | 4,320 | 5,856 |
  | `gt` | 8,672 (over) | 10,288 | 5,104 | 6,656 (1,536 left) |
  | `gl`, `glw` | 5,040 | 6,560 (1,632 left) | 4,336 | 5,792 |
  | `gc` | 3,360 | 3,360 | 3,232 | 3,392 |
  | `gw`, `gb`, `gr`, `gv` | 3,024 | 3,024 | 3,232 | 4,464 |
  | `g` | 3,568 | 3,568 | 3,776 | 5,008 |
  | `ui` | 3,360 | 3,360 | 3,632 | 3,792 |
  | `q` | 3,696 | 3,696 | 3,536 | 3,696 |
  | `l` | 3,568 | 3,568 | 3,408 | 3,568 |
  | `s` | 3,664 | 3,664 | 3,504 | 3,664 |
  | `setup()` (the boot; before: c465f15's, by the new tool) | 6,064 | 7,616 | 5,552 | 7,104 |
  | `loop()` (before: the same) | 4,912 | 6,288 | 4,912 | 6,288 |

  (After: the console's measuring frame is in each; `gs` 304 B less and
  the boot 512 B less than on c465f15, `Container::open()`'s; the rest as
  on c465f15. The boot's "log line" column counts D's reads through the
  VFS, the console's path; the boot's own reads go through FatFs
  directly, about 6.0-6.1 KB with the line, 6.5-6.6 KB with an
  interrupt's frame on top as MEASURED above. No console path reaches 8
  KB; `gt` with the log line leaves 1,536 B, and an interrupt's frame on
  top would take its line under LOW, not over the end.)

### Library log lines and the serial port

The console and the firmware's own `[...]` lines print through `Serial`,
the IDF's UART driver: a writer sleeps while the driver's FIFO is full.
The libraries' warnings and errors (`CORE_DEBUG_LEVEL=2` prints W and E:
`log_w()`/`log_e()`, and `ESP_LOGW`/`ESP_LOGE` in Arduino code, which the
core turns into those: ESP32-A2DP's `connect_to()` at every page of the
headphones, the SD driver, Preferences) go out on whatever task logs them,
through the ROM's printf, a character at a time straight into the FIFO.

- **What was wrong.** After each such line the Arduino core spun, with no
  yield, until the UART was idle. While the console prints a long list in
  one go (`ql` on a 20k-track card, about 100 KB: 9 s at 115200 baud; `l`
  with a full queue, longer) the UART is never idle, so the logging task
  spun until the list ended. On 2026-10-11 a page of the headphones
  during `ql` held Bluetooth's task on CPU 0 there for over 5 s: the task
  watchdog fired ("IDLE0 (CPU 0) did not reset the watchdog", "CPU 0:
  BtAppT") and the board restarted.
- **What the firmware does now.** Right after `M5.begin()` starts Serial,
  `setup()` turns the core's debug UART off (`Serial.setDebugOutput(false)`:
  no wait after a line) and puts the ROM's own UART writer back under the
  ROM's printf (`esp_rom_install_uart_printf()`, the one the IDF installs
  at boot, which turning the debug UART off unhooks). Library lines still
  print, byte for byte as before; each character waits only for room in
  the FIFO (87 us at 115200 under a flood), never for the line. The writer
  is in ROM: safe with the flash cache off, no IRAM. Nothing turns the
  debug UART back on (`Serial.begin()` leaves it alone, `Serial.end()`
  resets it only while it is Serial's).
- **Unchanged.** A library line lands among the console's bytes as before
  (two writers to one FIFO: it can split a console line, a screenshot's
  row among them, and comes out whole unless its task is held off for
  about 10 ms in the middle of it). The IDF's own log lines and the
  panic output (the task watchdog's lines, a Guru Meditation, the
  backtrace) never waited for the line and print as before. The console's
  long prints don't pause for the line: with nothing waiting for it to go
  idle, a pause would only slow them.

## Bluetooth

`BtSink` connects to the headphones the listener paired on the Pair screen
(Output > Pair new headphones: the audio devices nearby, with their kind
and signal, and only the one tapped is connected to). It never picks a
device by itself (`SinkSearch`, lib/core, host-tested): with none
remembered, a release build doesn't scan at all, at the boot or on any
ask (a play waiting, Connect, a B hold, console `o` or `Pr1`, the Pair
screen closing), and stays quiet, connectable only; a device a scan finds
is taken only by the name a developer build was given (`BT_SINK_NAME`,
changed with the console's `c<name>`), never by signal strength alone
(that once picked a TV in the next room), but for one scan after the
console's `Bs`. The library's stack-up isn't used: it sleeps 10 s once
the profiles are set up, the Core2 unconnectable meanwhile (Bluedroid
starts that way), and only then pages the remembered headphones or scans.
Headphones that try to come back by themselves in those seconds (switched
on with the Core2, or dropped by its restart) find nobody, and may go on
to another device they know; a play asked for meanwhile spent half its
wait before the first page went out.
`PlayerA2dp::av_hdl_stack_evt()` does the same set-up, call for call
(compare the two on a library upgrade), waits 0.3 s for the A2DP service
to register itself (`kStackSettleMs`: a connect before that hangs the
stack's state machine), and then the Core2 is connectable and the
planner pages, scans by name or rests: `[bt] stack up in 3xx ms,
connectable; reconnect: ...`. It remembers the
device it connected to, and all along it stays connectable (never
discoverable) so the headphones can reconnect by themselves; other devices
are refused. How it looks for them while no link is up is
`ReconnectPlanner`'s (host-tested with a model of the glue and the library;
[ENERGY.md](ENERGY.md) item 1: the old cycle, pages then a minute of inquiry
forever, cost +35.5 mA for as long as they were away):

- **Burst**: on a drop, at boot and on a listener's ask (a play waiting for
  them, Connect or a tap on the card, a B hold, console `o`), 3 pages, 8
  on a listener's ask (`kAskPages`): one at once, the next 2 s after the
  last has had its answer (refused, or the 5.12 s page timeout;
  `kBurstPauseMs`): ~20 s for three, ~56 s for eight, the radio paging for
  three quarters of it. (They began 10 s apart, the library's heartbeat,
  three for an ask too, until 0.15.0: 25 s, and a play's wait covered two
  of them.) The pause is the Core2's own page scan's turn (every 1.28 s),
  so headphones paging the Core2 at that moment get in. A page whose end
  is never reported is followed 10 s after it began. A page already on
  its way is the burst's first try, never paged over.
- **Measured on the device** (2026-11-17: Powerbeats Pro, Bluetooth power
  Normal, a build that leaves the card alone; "old" is main 241642d's
  Bluetooth code flashed beside it, the same evening):
  - A restart while linked: linked 6.6-7.1 s after the reset, 6 of 6
    (old: 14.7-17.3 s, 7 of 7). Held in reset for 60 s, then on: 4.5-5.2 s
    (old: 14.6-15.6 s). `[bt] stack up in 323-330 ms`. Once the headphones
    connected in by themselves, about 5 s after the reset (their link's
    timeout): `page: a connection to them exists already (they were
    connecting too), after 1543 ms (HCI 0x0b)`, then `the headphones
    opened a radio link by themselves: A2DP next`. The old build can't be
    connected to at that moment.
  - After a link ends they answer no page for a while: 11 to 22 s after
    the Core2's Disconnect, 24 s after they closed it themselves. Every
    page meanwhile is `no answer (the page timed out), after 513x ms (HCI
    0x04)`; of the listener's 11 pages off the phone 6 were, and every ask
    still linked within three tries (0.9 to 20 s after the tap).
  - **Connected to a phone they hardly listen for pages.** Twice, five
    pages in a row timed out and the sixth was answered, 38 and 41 s
    after the first. With three tries the ask failed its first round and
    linked on the second's third try (the listener's report: 2 to 4
    rounds); with six, the same case linked from one tap, on try 6, with
    half a second to spare, so an ask has eight (~56 s; eight weren't run
    on the device: the count is the only change from the build that was).
    Nothing refuses: they aren't listening. Disconnecting them from the
    phone first avoids it; the eight tries are for when the listener
    doesn't.
- **What a page came to** is in the log, from the stack's reports of the
  radio link under A2DP (the ACL: `ESP_BT_GAP_ACL_CONN_CMPL_STAT_EVT`,
  which comes with a status for a page nobody answered too, and
  `ESP_BT_GAP_ACL_DISCONN_CMPL_STAT_EVT`; noted on the BTC task, said by
  BtAppT): `[bt] page: no answer (the page timed out), after N ms (HCI
  0x04)`, `[bt] page: answered after N ms: setting up A2DP`, `[bt] the
  headphones opened a radio link by themselves: A2DP next`, and when a
  link closes, why: `[bt] the radio link closed N ms after it opened,
  before A2DP was up: <reason> (HCI 0x..)`, `[bt] the radio link
  closed: closed by the headphones (HCI 0x13)`. A try that fails after
  its page was answered is a different fault from one nobody hears; the
  log now tells them apart. The radio link's notes behind those lines
  (up, theirs, A2DP over it, the address they are about) are
  `RadioLinkNotes` (lib/core, `test_radio_link_notes`): they also count
  the link's set-up for the card's scheduler (METADATA.md 3.3.9, "The
  radio link's set-up", 2026-11-19), so every close goes to BtAppT, the
  noted radio link's clearing them whatever the remembered addresses
  became, and a page's failure while their radio link is up keeps them
  (`[bt] page: not needed, their own radio link is up (HCI 0x0b: ...)`,
  or `... their own radio link up: kept` for another code).
- **A link the headphones open themselves** is theirs to finish: for 4 s
  (`kTheirSetupMs`) no page of the Core2's goes on top of it (a connect
  then is the stack's collision case). If no A2DP has come over it by
  then, the Core2 opens it from its side, as a phone does when a headset
  connects and stops short: a burst whose first try needs no page, also
  from resting or the back-off (`[bt] the headphones' own radio link
  brought no A2DP: connecting over it from here`).
- **Back-off**: then one page at 30 s, 1, 2 and 5 min, then every 5 min.
  Never an inquiry while headphones are remembered (it can't find them
  unless they are in pairing mode); a scan found running is stopped.
- **Resting**: after 15 min without an answer, or at once after the burst
  while nobody is around (the screen off and nothing playing or waiting,
  and not lost: a drop while listening pauses the player itself, and the
  listener may still wear them, so that gets the whole back-off;
  `BtSink::setQuiet()`, fed with the screen policy's Off, the glance
  counted as off: nothing on it acts, and it may be a pocket's), no pages and
  no scans: connectable only, so headphones
  that are switched on or taken out of their case come back by themselves.
  A listener's ask starts a burst again.
- **Scan by name**: only with none remembered and a name to look for
  (`sinksearch::mayScan()`: a developer build's `BT_SINK_NAME`, not after
  Forget; or `Bs`), for 2 min after the boot or an ask, then resting. A
  release build never gets here: with nothing remembered, `start()` goes
  straight to Resting. A device it finds and fails to connect to is
  remembered by then: a burst pages it.

The library's own auto-reconnect is kept disarmed outside a pairing (its
"retries exhausted: start discovery" branch must never run): every
background page is the planner's, carried out on BtAppT from its
heartbeat and the loop's 250 ms ticks. A failed connection (also a first
pairing) never ends in a dead end: a burst, then the back-off, and the
listener's Connect at any time. On connect the output switches to
Bluetooth; a real disconnect pauses playback.

`BtSink` wraps `PlayerA2dp`, a subclass of ESP32-A2DP's `BluetoothA2DPSource`
(in `BtSink.cpp`) that makes it behave like a phone. All its state lives on
the library's app task (BtAppT); the loop task only posts work to it (also
forgetting the remembered headphones). The decisions are made in `BtControl`
(lib/core), which ties the media stream and the volume together and is
host-tested with both; `PlayerA2dp` feeds it the stack's events and carries
out what it returns.

- **Volume** (`AbsVolumePolicy`, host-tested). The library's volume path is
  off (it scaled the PCM with truncation and echoed every headphone volume
  change back). Headphones that report volume changes get the Bluetooth volume
  as AVRCP absolute volume; once they accept it (or change it themselves) the
  Core2's gain stays at a fixed -2 dB of headroom, and their buttons change
  the volume shown without it being sent back. Others get a software volume
  (dB-linear over 40 dB). Every link starts in software mode at the safe level
  and at most 60 %. The gain stage (`GainRamp`) falls in ~23 ms, rises at
  most ~20 dB/s, and fades in over ~46 ms when a stream (re)starts. The
  speaker and Bluetooth keep separate volumes.
  Hearing safety: what the listener hears is the headphones' own level (unknown
  until they report it) times our gain, and SET_ABSOLUTE_VOLUME changes their
  level at once. So a command the listener didn't ask for only reaches them
  while nothing from us is heard. Before anything has played on a link, the
  first SET_ABSOLUTE_VOLUME (the probe) goes out while no media flows, a new
  stream waits until it is answered (or ~1.5 s for AVRCP to show up, up to
  3 s once it is connected; 2 s for the answer, then 1 s more in case they
  apply it late), and the first stream fades in from silence straight to the
  handed-over level. Headphones whose AVRCP comes up after playback started
  (Powerbeats Pro: ~7 s after the link), or comes back after dropping on a
  link that has played, get a late probe: the volume is capped at 60 % as on
  a new link, our gain fades to silence (~23 ms), and the command goes out
  800 ms later, once that silence has passed ESP-IDF's frame queue and the
  headphones' own buffer (or once nothing has streamed for 800 ms: at once
  after a longer pause). The stream keeps running, silent; an answer within
  1 s hands over and our gain rises from silence at the gain stage's slow
  rate (~2.4 s to the headroom), no answer brings back the software level
  the same way. The listener's volume presses during a probe are sent and
  restart its timeout, but a probe ends at the latest twice its timeout
  after its first command. Only an answer counts: an ACCEPT for more than
  the command it answers asked for (a stale one, or a level of their own),
  or an echo louder than what we now ask for, gets ours again instead, if
  that brings them down, and not again in reply to the answer to that
  repeat: headphones that can't set our level (they round up, or have a
  floor) would otherwise trade commands and answers with us for the rest
  of the link. A notification of theirs at or below ours hands over at
  their level, which is sent back once so that a command of ours still on
  its way can't land after it and raise them (the same when their report
  ends a probe after a stream they started themselves has played), and a
  new stream waits until that is answered (its ACCEPT or echo, at most 2 s):
  what was on its way lands before the stream, not ~1 s into it. During a
  late probe's dip the silence waits for it too. A notification names no
  command; only an ACCEPT shows that one of ours has landed. So a
  notification near it only counts as its echo once every older command of
  ours has an ACCEPT (paired by order), and none left our short history of
  commands without one; one near an older command with no ACCEPT answers
  nothing either. Before that, a key of theirs near either (headphones with
  fine steps) looks the same: it answers nothing and uses nothing up, so
  their ACCEPTs still pair with our commands in order, and the volume shown
  doesn't follow it either (echo or key, the command that waits lands after
  it, and they end at that). Headphones that only notify wait the 2 s out.
  After an
  unanswered probe their level is unknown, and any command could be the
  first they apply, at once, from their own level (even a volume step down
  could raise them), so the listener's volume is no longer sent at all: our
  gain alone follows it. A later ACCEPT or echo of a volume we sent (the
  probe, or ours again after an answer above what a command asked for)
  then also hands over: before anything has played with a lift, and the
  listener's volume sent if it changed (a new stream waiting for its
  answer, as above); after, they end at the last value sent (the volume
  shown comes down to it if the listener rose since, and a step down since
  is sent now), and our gain rises slowly from the software level to where
  they are, but only once that step down is answered: until it lands they
  are at what they confirmed, louder than the listener chose. Headphones
  that confirm late are slow, so both waits last as long as they took to
  confirm (2 to 6 s). Their own change first means the listener sets their
  level there: if a louder command of ours may still be on its way, their
  level goes back once (the volume shown instead, if lower), and the link
  stays in software mode.
  Apart from the listener's own volume
  step and the fade back after a stream restarts, our gain only rises at
  that slow rate once audio has played. (That includes the narrow race of a
  stream the headphones start themselves during the probe: our data
  callback runs before STARTED reaches BtAppT, so the handover still looks
  pre-audio, and the gain stage, finding the stream's restart used up,
  ramps to the handover level instead of lifting.) Residual risk, from
  latency: a probe the headphones apply after its timeout and grace, once
  audio plays in software mode, raises their level to what we sent for
  volume p while it plays: heard as their level for p times our gain at
  that moment (the software gain for the volume shown, which the listener
  may have raised since), never above what absolute volume gives for p.
  The same bound holds for a command still on its way when a stream, or a
  rise of our gain, held for an answer goes ahead after its wait without
  one (headphones slower than that), or after an ACCEPT paired with it by
  order that was an older command's (more than one of ours left the
  history unanswered, so the pairing runs late).
  And in absolute mode, a report of theirs that overtakes a command of ours
  still on its way can leave the volume shown above their level until they
  report again; a step down from it then sends the level shown. A notification
  counts as an echo of ours only if it matches a command they haven't
  confirmed yet (within 4/127, or what their ACCEPT said), so their own
  steps reach the UI, except one near a command of ours on its way while a
  new stream waits for an answer (if the command that waits is then dropped,
  the volume shown stays at it until they report again). Volume steps travel as steps to BtAppT, so
  quick presses are never lost. The headroom (-2 dB) can be changed from the
  console (`h<n>`, not saved) to find where loud masters start to distort.
- **Media stream** (`StreamControl`, host-tested against the event orderings
  ESP-IDF produces). Started (CHECK_SRC_RDY, then START) as soon as Bluetooth
  is the output and the player plays, retried after 1, 3, then every 10 s;
  suspended 3 s after playback stops, or at once after a pause from the
  headphones' key: ESP-IDF's AVRCP target can't report the play status, so
  they pick PLAY or PAUSE for their button from the stream. One media command
  at a time, and one unanswered for 3 s is given up on, as is a START that was
  acknowledged (ESP-IDF's stop_tx acks any pending command with SUCCESS) but
  never reported STARTED. The data callback fades in after a START or a new
  link; a late callback alone (congestion, a flash write) doesn't restart
  anything. A stream the headphones suspend themselves pauses the
  player and isn't restarted until it plays again; one they start themselves
  (ESP-IDF suspends it at once) is not ours and doesn't pause anything. The
  library's own media handling (heartbeat starts, its connecting-state
  guesses) is bypassed.
- **Buttons.** The AVRCP target is on: play, pause/stop, next, previous and
  volume keys become `BtSink::Event`s, queued to the loop. What the transport
  keys do is `HeadsetKeys` (host-tested): headphone input never starts music
  that wasn't playing, since in-ear detection and a bud being adjusted send
  keys too. Play and pause are commands, never toggles. Play only resumes
  paused playback (stopped, e.g. after a boot and an automatic reconnect, it
  does nothing), and never a pause the sleep timer made
  (`PlaybackController::pausedByTimer()`: in-ear detection sends Play
  when a sleeper turns over; the Core2's own play resumes it). Only a key
  that acted counts as input for the idle power-off (`HeadsetKeys::
  isInput()`: not an ignored Play or Pause, nor a cue after the timer's
  pause). Next and previous skip while playing; paused or stopped
  they only select the next or previous track, which the screen shows and a
  later play starts from its beginning. Previous past a track's first 3 s
  restarts it, as every prev does (see Transport): playing, from 0:00;
  paused, at 0:00 and still paused. The Core2's own buttons and the
  console keep toggling and skip-and-play.
- **On-device checks** the host tests can't cover (the glue in `BtSink.cpp`:
  event and address filters, what the library does between our hooks): boot
  with the headphones in their case, then take them out (they reconnect by
  themselves); switch them off for 2 minutes and back on (they page back by
  themselves; if not, the back-off's next page finds them: at most 30 s, 1,
  2 or 5 min after the last, and not at all once resting: then Play,
  Connect or a B hold); fresh NVS with pairing mode left mid-connect (the
  device found is remembered by then: a burst pages it, no reboot needed); `f` then reboot (a build with
  `BT_SINK_NAME` scans by name; a release build logs "no headphones paired ... not scanning" and the radio
  meter stays at 0); `Bf` (the next boot as a fresh unit) and `Bn` / `Bn0` (this session): the card reads
  "Bluetooth headphones / No headphones paired", a B hold and a play show "No headphones paired: Output > Pair new headphones"
  and stay on the speaker, nothing scans, and the following boot pages the stored headphones as before; while
  playing, caps arriving late must log `came up after playback started:
  dipping`, the music must go silent for about a second and then fade
  back in over ~2 s with `control=headphones` in the stats (or `no answer`
  and the software level), never jumping up; their buttons must then change
  the volume shown; pause from the headphones then play from them within
  3 s; while paused, next on the headphones shows the next track and stays
  paused, and their play then starts it.
- **The Output screen** (`OutputModel`, host-tested for its decisions;
  `BtSink` carries them out on BtAppT, the loop only posts asks, retried
  in order when BtAppT's queue is full). `BtSink::link()` publishes what
  the link is doing: Off, Paging (a burst: the try and of how many;
  `connect_to()` is overridden to count every page, the planner's and a
  pairing's library retries), Scanning (by name, none remembered),
  Backoff, Resting, Linked, PairScan, Pairing, and whether a device is
  remembered (Off too with none remembered and nothing to scan for: the
  card's "No headphones paired" [Pair new headphones]; a tap on the card
  opens the Pair screen too). The listener's asks: **connect()** pages the remembered
  headphones at once (a full burst, then the back-off; with none
  remembered, a scan by name for 2 min if there is a name to look for,
  else nothing: main.cpp doesn't even ask then, `nothingToFind()`: the B
  hold is refused with the toast "No headphones paired: Output > Pair new
  headphones" (a toast rather than the Pair screen: B works on every tab
  and from a pocket, and the Pair screen's scan would start from a press
  that asked for none; the card's Connect or Try again, refused the same
  way, shows it too), and a play on Bluetooth doesn't wait
  (`PlayGate`'s NotPaired: paused at once, the same toast, the output
  left as it is));
  **disconnect()** lets go (or stops a page) and stops trying: no paging,
  no scanning, not connectable, and the headphones coming back by
  themselves are refused, until the next connect(); **startPairScan()**
  runs inquiry rounds back to back and lists every audio device (class of
  device: the rendering service or the Audio/Video major class; the name
  from the result or its EIR) into a `BtScanList` in PSRAM, under a
  spinlock (its version, which the Pair page polls, moves only when what
  the list shows changed: a device came, a name or a kind, a signal
  crossed a bars step; every result moved it until 0.12.0, and the page
  drew its whole list again several times a second), connecting to none (the library would connect to the first
  that matches), while the background search is held off (the Pair page
  stops it after 2 min, `PairSearch`, checked every UI pass so a dialog
  over the page doesn't keep it running, or when the screen goes off; it
  holds a lit screen lit meanwhile, `Ui::pairSearching()`, see "The
  screen's power" under UI; then it
  offers "Search again": **pausePairScan()**, which keeps the background
  search held off while the page is up, so the old headphones aren't
  paged while new ones are picked; closing the page without a pairing,
  **stopPairScan()**, starts a burst); **pairWith()**
  lets go of the link that is up first, then pages the picked device with
  the usual tries: it becomes the remembered one (NVS) only once linked,
  and the sink name becomes its name (the name shown until theirs is
  read; in a build with `BT_SINK_NAME`, a later scan by name finds it);
  a pairing that fails puts the old address back in RAM (NVS still has
  it) and stops there; a Cancel while the old link is still being let go
  ends the pairing the same way. The Pair list leaves out the headphones
  linked now (multipoint sets stay discoverable; "pairing" with them only
  let them go), and picking them anyway just makes them the output.
  **Each search is in the serial log** (`PairFinds`, host-tested): the
  BTC task posts every result, audio or not, into a ring in PSRAM
  (one copy under the scan's spinlock; it never prints: it runs the audio
  too), tagged with the loop's count of searches opened and closed, so a
  result the inquiry still delivers after its search ended is nobody's.
  The loop drains it every pass (`BtSink::update()`), tells the results
  apart by address (48 devices a search; past those only counted), and
  prints one line per audio device the first time the search sees it,
  `[bt] pair: found "<name>" (headphones, class 0x240404), rssi -62, the
  remembered headphones [<address>]` ("(no name)" without one; "linked
  now: not listed" for the headphones linked now), one more when a
  nameless one's name comes later, and nothing for repeats or other
  devices. That name mostly comes as a result of its own: a device that
  answers the inquiry without its name in the EIR is asked for it once
  the round ends (Bluedroid's remote name request), and the answer is a
  result with the name only (no class, no RSSI); the line prints the class
  and RSSI the device was found with. (The list keeps "(no name)" for it:
  a name alone isn't listed.) Whatever ends the scan ends its log with a
  summary (startPairScan() opens it; pausePairScan(), stopPairScan(),
  pairWith(), connect() and disconnect() close it): `[bt] pair: the
  search saw 9 devices in 81 s, 2 of them audio: "SPYDRONE" (remembered),
  (no name); 41 inquiry results`, or `the search saw nothing in 120 s
  (not one inquiry result)`, with any results the ring lost. Before it, the
  results only filled the list, and a search that failed couldn't tell
  "saw them and missed them" from "saw nothing" (2026-10-04).
  Forget from the screen forgets and disconnects, no restart, and **for
  good**: a saved flag (NVS `bt_forgot`) stops every scan by name in a
  build with a name (the boot's, the search's with none remembered, a B
  hold's), so the forgotten headphones can't come back by their name; the
  next pairing clears it (the console's `f` still restarts and, in such a
  build, scans by name). A release build never scans by name anyway. `BtSession` (main.cpp's)
  holds what the listener asked: **the audio stays on its output until the
  headphones they asked for are linked** (the card, Connect, the B hold
  only connect; the Connected event moves the audio, as it always did,
  and when it was asked for, a toast "Now playing on SPYDRONE" and two
  ticks say so), a connection whose tries run out (the link goes on to
  Backoff, Resting, Scanning or Off) is Failed, and so is a connect with none remembered (a
  scan by name) after 30 s; a link let go on purpose (Disconnect, Forget,
  a new pairing) drops without the "lost" dialog (expected for 10 s at
  most while the link stays up). A pairing started while other headphones
  are linked only counts a new link (the old one is still up for a
  moment), and the Connected event and the link's phase, seen in either
  order, give the same answer (`BtSession::onConnected()`), so the new
  name is always kept. Every move off the headphones pauses first
  (Disconnect, Forget, the speaker card, pairing others); a cancelled
  connection leaves music already on the speaker playing, whether the
  Speaker row or a B hold cancels it. The
  card's codec line comes from the SBC configuration ("SBC 44.1 kHz": its
  rate kept in Hz, written as the UI's language writes a rate,
  `btDetailText()`) and the delay report. A pairing scan while headphones stream costs airtime:
  the Pair screen is the only thing that runs one.
- **Developer tests that leave the pairing alone** (the console's `B`):
  `Bs` arms auto-pair by signal for the next scan (RAM only, off at boot,
  logged; used up by the device it takes, a link, the scan's end, or
  anything that ends or replaces that scan: a Disconnect, the Pair
  screen, a pairing, the search resting) and starts that scan as a
  connect would (refused while
  headphones are remembered: they are only paged). The **fresh-unit test**
  makes `BtSink` behave as if nothing were remembered and the build had
  no `BT_SINK_NAME`, without reading, erasing or changing the stored
  address or the stack's bond: `PlayerA2dp` overrides the library's
  `read_address()` / `write_address()`, so the remembered address lives
  in RAM meanwhile (the library's `start()` finds none; a pairing made
  during the test is remembered in RAM only), and the sink name and
  Forget aren't saved. `Bf` saves a flag (NVS `bt_fresh`) and restarts:
  the next `begin()` uses it and clears it, so only that boot is the
  test. `Bn` is the same for the running session (RAM only; refused while
  linked, pairing or on the Pair screen), `Bn0` ends it and reads the
  stored address, name and Forget again. With nothing to find, the card's
  title is "Bluetooth headphones", not a name left in RAM or NVS
  (`BtSink::shownName()`), as on a fresh unit.
  **Checked on the device** (2026-09-30, a build with `BT_SINK_NAME`, the
  stored headphones asleep): a `Bf` boot logged "no headphones paired, and
  nothing to scan for: not scanning, connectable only", then no device
  found and no `[stats] bt` line (search resting, radio 0 %) for 6 min; the
  card read "Bluetooth headphones / No headphones paired" [Pair new
  headphones]; a B hold showed the toast and stayed on the speaker, as did
  console `o` (logged); a silent play played on the speaker, nothing
  scanned. Pair new headphones from the card scanned (30 s, until the
  screen went off and stopped it), listed nothing, and after it closed the search
  rested and the radio went back to 0. The next boot paged the stored
  headphones (the same address) with no inquiry; `Bn` behaved as `Bf`
  (the same card and toast), `Bn0` remembered them again; `Bs` with them
  remembered is refused. Not run: `Bs` scanning (it would take any device
  at -55 dBm or closer).
- **Play while the headphones aren't connected** (`PlayGate`, host-tested
  with the player, `BtSession` and `ButtonPolicy` in `test_play_gate`). The
  bug it fixes: the headphones dropped overnight while idle, the output
  stayed Bluetooth with the old background cycle scanning, and play went to
  "Playing" at 0:00, "connecting...", for good (the decoder filled the
  ring, the stream stayed suspended; no explanation, timeout or way out).
  Now play from anywhere (the button, B, the Library's Play, the Queue's
  Play now, a resume, a skip) while Bluetooth is the output and the link
  is down makes the player **wait** (`PlayState::Waiting`: nothing starts,
  the position holds) and `PlayGate` (fed every loop pass after
  `BtSession`) **connects at once**: `BtSession::connect()` and
  `BtSink::connect()`, the paging burst ("try 1 of 8"), not the back-off's
  next page, and from resting too. A page still on its way (within the
  page timeout, `ReconnectPlanner::kPageMs`, and not answered yet) isn't
  paged over: it counts as try 1 of a full burst, so a wait that begins at
  a burst's last try (or a back-off page) doesn't fail with it. While the Pair screen has the
  radio (its scan, or a pairing) only the session is asked (a pairing's
  own session is kept): the scan isn't stopped for a B click. The "lost"
  mark goes (the tab bar and the card say Connecting). The link comes up:
  the wait is released and plays on them, "Now playing on SPYDRONE"
  (said once: the Connected event's own toast is skipped while the gate
  waits). The tries run out (`BtSession::failed()`: ~56 s, all eight made,
  each with its answer) or 65 s pass (`kBackstopMs`: for a try answered
  late whose link is still being set up; it was 20 s while an ask had
  three tries that began 10 s apart, and usually ended the wait as the
  third began): the wait ends **paused**, and a notice says
  "Couldn't reach SPYDRONE. Are they on, out of the case, and not
  connected to your phone?" with Try again (a new wait and burst) and
  Play on speaker. The session's ask is **withdrawn** as failed
  (`BtSession::withdraw(true)`: no disconnect), so the card ("Couldn't
  connect") and the tab bar turn red with the notice while the tries left
  and the back-off go on quietly; a link they bring later closes
  the notice and is no answer to anything: nothing plays, no "Now playing
  on". A tap on the play button (a spinner while waiting) or a B click
  cancels the wait (paused); a B hold, Disconnect or Cancel on the card
  end it paused too (every move to the speaker pauses first;
  `pauseIfPlaying()` counts a wait as playing). A wait that ends any way
  but a link withdraws its ask the same way (`withdraw(false)`: the radio
  left as it was), so a link after a cancel says nothing either. **Play on speaker** is the one way out that plays: the
  listener's explicit choice, the wait ended paused first, the speaker
  made the output as the Speaker row makes it (a connection on its way
  cancelled), then play, at the speaker's own volume
  (`PlayGate::playOnSpeaker()`). The output moving away by itself (silent
  test mode) ends a wait paused. With no headphones paired and nothing
  that scans for any (`BtSink::nothingToFind()`: a release build, the
  fresh-unit test) there is nothing to wait for: the wait ends paused at
  once (`Do::NotPaired`), nothing is paged or scanned, the output stays,
  and the toast says "No headphones paired: Output > Pair new
  headphones" (not while the Pair screen scans or pairs: then the play
  follows that). Headphones dropping while idle stay
  quiet (no dialog), but the Output tab shows them lost and Now Playing's
  output line says "SPYDRONE (not connected)". The name shown is the
  headphones' own (read at each link), or before any link the name
  looked for.
- **Diagnostics.** Once per connection: the SBC configuration, the delay
  report, the headphones' AVRCP features and notifications, and how long a
  stream took to start. The `s` stats add a `[stats] bt` line: volume and who
  applies it, gain, headroom, stream state, longest gap between data
  callbacks, dropped events, BtAppT stack left, the search (`search=burst`,
  `backoff`, `resting`, `scan`, `idle`) and `radio=N%/min`, the share of the
  last minute spent paging or scanning (`RadioMeter`, sampled on BtAppT's
  ticks: ~85-100% with the old cycle, ~0 resting). Unlinked and not the
  output, the line shows only while the radio looks or did in the last
  minute. Each page, scan and phase change logs a `[bt] reconnect:` line
  (`paging ..., try 2 of 3`, `backing off`, `resting (why)`).

## Sleep timer

The listener's "fell asleep with music on" (docs/ENERGY.md section 3;
`SleepTimer`, `FadeStage`, host-tested in test_sleep_timer). Choices, RAM
only: 15, 30, 45, 60 or 90 min, End of track, End of album (the next
entry on another album; with no album, another folder), End of queue.
Now Playing's "..." > Sleep timer opens its sheet (`SleepSheet`: the
minutes, the three ends, and while one runs +10 min and Turn off in red;
the running choice outlined). main.cpp's `stepSleep()` feeds the timer
every pass before the player and carries out what it says:

1. the fade, our gain only (the stage above): a timed choice over the 30 s
   after it expires, linear in dB to -40 dB then 0; the ends over the
   track's last 10 s when its length is known. It only falls by itself: a
   skip keeps it, and only +10 min, Turn off or another choice bring it
   back, at the slow rate. After a skip the length counts only once the
   backend has started the new track (`EntryStart`: until then it reports
   the old one's end, which would fade the new track at once; the
   backend's `trackSeq()` counts its starts and its gapless advances, so a
   join counts as the new entry's start however late the loop takes it);
2. the pause (`pauseByTimer()`, or the player's own at the boundary:
   `setPauseAfterTrack()`), never a stop, the output never moved; a pause
   during the fade, or an expiry while paused or waiting for the
   headphones, goes straight here;
3. once nothing has played for 250 ms: the fade back to 1.0 and the screen
   off (`ScreenControl::sleepTimerOff()`; the pocket guard for any wake);
4. 5 min later, unless something played: `releaseHeadphones()`, the drop
   expected (no dialog), the reconnect resting, still connectable, the
   output still Bluetooth (a later play pages them through PlayGate). A
   play in the moment between the release and the drop (the link still
   up) is paused when the drop comes (`BtSession::onDisconnected()`), so
   nothing "plays" without a link and the headphones never start music
   when they come back.

The player's `NextGate` (main.cpp's `SleepGate`: `SleepTimer::endsAt()`,
End of track always, End of album or queue on its last track) keeps the
track after the boundary from being decoded ahead for a gapless join, so
the pause at the boundary hears nothing of it; it is decided in the same
update that makes an album's last track current (GAPLESS.md section 5.4).
Chosen too late to take the next track back out of the ring, the player
pauses at the advance instead, with at most the cut's latency and the
pause's 1.5 ms fade of it heard.

+10 min never leaves less time than before (`SleepTimer::canExtend()`):
End of album or End of queue before its last track can't say what is
left, so +10 min is dim and does nothing there.

During the fade any touch, strip press or PWR wake (swallowed as usual)
shows the toast "Sleep timer: fading" with +10 min and Turn off (in the
dark only a wake does: the PWR key, or a touch with Touch when off on
Wake; a touch Nothing ignores, and the glance's, aren't input, and the
glance shows the fade as its moon's "fading"), the only
controls that act on it; they come before an open sheet's (the toast is
drawn over it) and take a tap to y 77 (with no sheet or overlay up:
over the playlists' name pad, since 2026-12-08, y 72-77 is its first
key row's). A screen lit when the fade starts
stays lit while it counts down to the pause (the screen's `holdLit`,
below; `SleepTimer::fadeCountingDown()`: a timed fade's 30 s, a track's
fade in the boundary track's last 10 s); the pause's screen off still
turns it off. A track's fade held after a skip (until the new track's
last 10 s, or the album's end: minutes) keeps its toast but doesn't hold
the screen, which times out as ever. Both raise the level, so neither
acts on a clamped edge reading or on the touch that attended a screen
woken from off (`SleepTimer::toastTap()`, `ScreenPower::
landedUnattended()`): a pocket's second contact lands on a lit toast;
the listener's next tap acts. After the timer's pause the headphones' Play is
ignored (HeadsetKeys); the Core2's play resumes. Console: `T` status,
`T<min>`, `Ts<sec>` (tests), `Tt`, `Ta`, `Tq`, `T+`, `T0`; each step logs a
`[sleep]` line. The idle power-off (below) follows the timer's pause.

## Idle power-off

The device turns itself off after N minutes idle (docs/ENERGY.md item 4;
`IdlePolicy`, host-tested in test_idle_policy): "Turn off when idle" on the
Output tab, 10 / **20** / 60 min / Never, saved (NVS "power"/"idle_after",
`app/IdlePower`, written once the taps rest). Idle means all of these: the player Stopped or Paused
(not Playing, not Waiting for the headphones); not on USB (the power
chip's status, read once a second by `ScreenControl`: by
`M5.Power.getType()`, the AXP192's ACIN or VBUS, the AXP2101's VBUS (the
Core2 v1.1 has no ACIN), and any other chip counts as USB, so a board it
can't read never powers itself off; not read yet counts as USB); no Pair screen scan or pairing; no queue write under way
or edit waiting (`QueueStore::busy()`; not a write that failed and waits its
retry); no library write under way (`LibraryWrite`: the library's update
step or a compaction of the tag records, docs/METADATA.md 3.3.9, fed by
`CardTasks::libraryWrite()`: every compaction step, and the update step
from its fence (the queue's flush: its memory is the build's) to its
save's end on the card worker, METADATA.md 3.9); no screen of its own
(calibration, a spike tool). Anything that
blocks restarts the countdown when it goes, and so does any input: a touch
or strip press (a waking one too; not one Touch when off ignores on an
off screen, nor the glance's, or a pocket would keep the device on), PWR,
a headphone key that acted (not a
Play ignored after the sleep timer's pause, a Pause while paused, a cue
after the timer's pause: `HeadsetKeys::isInput()`), a console byte. So it
counts from the pause, the sleep timer's too.

main.cpp's `stepIdle()` feeds it each pass after the player and carries it
out:

1. **The warning**, the last 30 s: the toast "Turning off in 30 s" (counting
   down) with **Keep on** (`Toast::showIdle`). Any input ends it, the
   button included; so does anything that blocks. It is drawn on a lit
   screen only: it doesn't light a dark one (it may be night). On the
   glance (UI, "The glance") its countdown takes the glance's own line,
   in amber, without Keep on; the glance isn't held for it and its
   touches aren't input, so the PWR key is what keeps the player on. A screen
   lit when it appears stays lit, brightened, until it ends (the screen's
   `holdLit`, below), so it can't go dark partway through the countdown
   (checked on the device from bright and from dim; an off screen stays
   off: ENERGY.md, "Device run: batch 3 follow-ups").
   In practice it is seen mostly with Screen off after: Never: the
   shortest idle length (10 min) outlasts the longest screen timeout (5
   min), and what keeps the screen lit also blocks the countdown.
2. **At the end:** `QueueStore::flushNow()` (a piece-wise write under way
   finished, or the queue written again whole if it changed since it
   began; an edit inside its 2 s written at once; the position), the note
   for the next boot (NVS "power"/"off_idle": the length), and the
   headphones let go the sleep timer's way (`releaseHeadphones()`: the
   drop expected, resting, still connectable, the output unchanged).
3. **The power**, once they are unlinked (at most 3 s, so they see a clean
   disconnect; unlinked is `BtSink::linkUp()` false, the loop's link up
   from CONNECTED until DISCONNECTED: the library's `connected()` goes
   false as soon as the disconnect starts, the stack's DISCONNECTING,
   0.15-1.5 s before the link is gone): the power status read once more (USB plugged in meanwhile:
   it stays on), haptics stopped, the settings the taps queued saved
   (`app/NvsLater`), then
   the play log's open play ended (stopped) and every play waiting written
   (`PlayHistory::flush()`; settings first, `lib/core/OrderlyEnd`: a card
   gone bad costs the plays alone, and 3 s at most, the flush ending at
   the first play the card fails and at its deadline),
   `Serial.flush()`, `M5.Power.powerOff()`
   (the AXP192's power-off bit; M5Unified then deep-sleeps with no wake
   source in case it didn't take). Input or a blocker during step 3's wait
   cancels it: the note is cleared, the headphones stay let go (a play
   pages them).

PWR boots it again, stopped where it was, at the second it paused at (the
resume point) if it was paused (the queue and position from the
card and NVS). The next boot reads and removes the note and, once the UI is
up, shows "Turned off after 20 minutes idle" for 6 s. Console: `I` status
(`[power] idle: off after 20 min; counting, off in 1142 s`, or what it waits
for), `I<min>` / `Is<sec>` a test length until restart, `I0` the setting's
again; for bench tests on USB, `Iu1` / `Iu0` tell the policy "on battery"
(until restart; the last-moment read of the AXP192 is the real one, so on
USB it logs `USB power at the last moment: staying on` instead of turning
off) and `Ib<sec>` leaves the note for the next boot's toast. Its log lines are `[power] idle: ...`, `[power] off after idle
(...)`, `[power] off now (...)`.

## CPU speed and Bluetooth power

Two settings on the Output tab after "Turn off when idle" (docs/ENERGY.md
items 6 and 7; the choices, lines and checks are `PowerChoices`,
host-tested in test_power_choices; `app/PowerSettings` keeps them in NVS
"power" and applies them):

- **CPU speed**: **240** / 160 MHz (`powerchoice::kDefaultCpuMhz`: 240, as
  ENERGY.md step 6a decided; 160 halves list scrolling with an MP3), NVS
  "cpu_mhz" (160 or 240; absent or anything else: the default), the same
  value as the console's `Pcb`. `PowerSettings::applyBootClock()` sets it
  first thing in setup(), before Bluetooth: 240 <-> 160 retunes the PLL the
  radio runs from, so it can't change at runtime. The row's line says what
  each costs: 240 "Smoothest lists, dancing", 160 "Slower lists, saves a
  little" (UiText). A tap opens a dialog ("Restart at 160 MHz?", [Cancel]
  [Restart]; its body from `powerchoice::cpuDialogBody()`: to 160 "Saves
  a little battery; lists scroll at half speed while music plays. Music
  pauses and picks up at the same second.", to 240 "The speed changes at
  a restart. The music pauses and picks up at the same second."); Restart
  saves it, pauses,
  flushes the queue and its place (`QueueStore::flushNow()`), leaves a note
  (NVS "boot_cpu"), lets go of the headphones the idle power-off's way and
  asks the speaker's pump to switch the amp off (`requestAmp(Off)`, as
  `Pa0`: the AXP192 isn't reset by `esp_restart()`, so a live amp would pop
  as its clock pins are reconfigured); `stepCpuRestart()` then saves the
  settings the taps queued (`app/NvsLater`), flushes the play log (the
  paused play ended, stopped, and written: `PlayHistory::flush()`; in that
  order, `lib/core/OrderlyEnd`) and calls
  `esp_restart()` (under the LCD lock) once the headphones are unlinked
  (`BtSink::linkUp()` false: the disconnect done, as the idle power-off
  waits) and the amp is off, at most 3 s later
  (`powerchoice::cpuRestartDue(now, asked, ...)`: a restart asked during
  the loop pass is stamped after the pass's `now`, which counts as 0 ms
  waited, not a wrap). The pause before the flush saves the resume point,
  so after the boot the entry waits, stopped, at the same second (as both
  dialogs say). The
  toast "Restarting at 160 MHz..." stays up until then. The next boot
  shows "CPU speed: 160 MHz" for 6 s, stopped where it was: nothing plays
  by itself. While a pairing is under way the restart isn't offered ("Wait
  for the pairing to finish"; `CpuTap::WaitPairing`, and
  `MainUiHost::setCpuSpeed()` refuses it too). After a `Pcb` that differs
  from the clock the row reads "240 MHz until a restart", and a tap saves
  the running speed back without a restart.
- **Bluetooth power**: Low / **Normal** / High, the BR/EDR TX power
  levels 0..2 / 0..5 / 0..7 (-12..-6 / -12..+3 / -12..+9 dBm), NVS "bt_tx".
  A tap takes the next, saved and applied at once (`BtSink::setTxPower()`);
  at every stack start `PlayerA2dp::bt_start()` sets it right after the
  controller is enabled, before Bluedroid, so before any page, scan or page
  scan. A link that is up keeps its level: after a change while linked the
  row reads "From the next connection" until the link goes
  (`BtLinkLevel`). No reconnect is forced.

About's "CPU speed, Bluetooth power" row shows both as they run ("240 MHz;
Normal (-12..+3 dBm)"). Boot log: `[power] CPU 240 MHz from boot (the
default)`, `[power] bluetooth power: Normal (-12..+3 dBm)`, `[bt] tx power:
-12..+3 dBm (levels 0..5), from the stack's start`.

## Dancing crab (proof of concept)

Each output copies what it plays into its own `AudioTap` (PSRAM, written only
by that output's task: the Bluetooth data callback before its gain stage,
the speaker pump after its read). The taps are on only while the Dance tab
is up and tracking (`DanceMode` switches them; off from boot, off while the
screen is off): a tap switched back on starts a new segment, so the tracker
never splices audio across the time it didn't see. The loop task feeds that to a
`BeatTracker` and draws the dancer for the frame being heard (the tap's
clock minus the output's latency). The dancer is a skin (`DanceSkin`): a
pixel-art crab by default (`CrabPose` maps the beat phase to layer frames
and offsets; its art, `CrabArt`, is generated by `tools/crab_art.py` from
`tools/art/crab.json` into flash, and `DanceView` blits it at 3x into an
RGB565 sprite in PSRAM), or the first stick figure (`DancePose`, an 8-bit
sprite). Console `m` or a tap on the dancer swaps them. Design, commands and
results: [MASCOT-POC.md](MASCOT-POC.md).
The tracker's scratch (2,048 mono frames, 4,096 B of PSRAM, carved at
`DanceMode::begin()` and kept) is read only while the tab is up. While it is
down it is lent (`DanceMode::lendScratch()`) to the listening stats' pages'
snapshot, and to the console's made-up views' (`uiSx1`, 3 and 4), and
`setActive(true)` takes it back before the
tracker reads into it (`dancelend::reclaim()`: the snapshot released; Library
and queue's Listening stats bullet; LISTENING-STATS.md 9.7).

**Frame rate** (`DanceRate` in lib/core, host-tested: test_dance_rate;
[ENERGY.md](ENERGY.md) item 8). The rate follows what the last frame
showed: **10 fps** while the dancer idles (no beat heard, as when paused,
stopped or starved, or no lock, with a dance weight of 0.5 or less);
dancing, **30 fps** at 240 MHz and a steady **24** below it (the clock
that runs, `getCpuFrequencyMhz()`, so the console's `Pc` counts too). A
fade in or out runs at the dancing rate until the weight passes 0.5, and a
locked beat that comes back is danced to from the next idle frame. Frames
are kept on deadlines (`dancerate::Pacer`), and a new rate starts over from
the last frame drawn, so there is no catch-up burst. With the screen off
the UI turns `DanceMode` off: no frames at all. Each change is logged
(`[dance] 10 fps (idle)`, `[dance] 24 fps (dancing at 160 MHz)`), and the
5 s `[dance]` line reads `fps=23.8/24 (dancing)`: measured / target.

## USB visualizer

While a computer plays music (mstream-terminal-player, or the reference
sender `tools/usb_viz.py`), it can drive the Dance tab's dancer over the USB
serial port. The spec, the plan and the tests: [USB-VISUALIZER.md](USB-VISUALIZER.md).
(Host mode pauses the player, `pauseByComputer()`, so no gapless join
happens during a session: its epochs are the computer's alone.)

- **The split.** The computer runs only the beat tracker's front end
  (`HopFrontEnd`, lib/core: the 8x box average, the DC blocker, two 150 Hz
  biquads, the low and mid band energy per hop of 512 frames, moved out of
  `BeatTracker` with no change in its output, bit for bit) and sends the two
  energies per hop. The Core2 feeds them to its own `BeatTracker`
  (`feedHop()`, at the epoch's rate: `setSampleRate()` rebuilds its tables
  for 48 kHz and back), so tempo, phase and confidence come from the one
  tracker tuned on the device. About 10 times a second the computer also
  says which frame of the track its listener hears now; `HostClock` follows
  the least delayed of those samples (a 2 s window's leading edge, snapped
  past 100 ms, otherwise slewed at up to 5 %) and stands in for
  `TapReader::audibleAt()` in `DanceMode::render()`.
- **The protocol.** ASCII lines that start with `@`, at the console's 115200
  baud: `@hello`/`@ok`/`@err`/`@bye` for the session, `@e` (an epoch: a
  track, a seek; its rate and BPM prior), `@h` (a hop's energies), `@c` (the
  heard clock), `@log`. `HostLine` (lib/core) routes the console's bytes:
  every byte from an `@` to the end of its line is the line's, never a
  single-key command (`f` forgets the headphones and restarts!), and an `@`
  abandons a half-typed command. Reading that starts mid-line (a boot while
  the computer sends, or bytes lost to a full receive buffer) would miss
  the `@`, so the console starts in Sync and goes back to it on a nearly
  full buffer: outside a line, a byte followed by more before 20 ms of
  quiet is a line's tail and is dropped to its terminator; a lone byte and
  then quiet is a keypress; 20 ms of quiet ends Sync. `HostLink` (lib/core, in the style of
  `IdlePolicy`) decides what each line means and what to answer: sessions,
  epochs, hop numbering (duplicates dropped, a gap restarts the tracker),
  the 3 s timeout, the decline after the listener ended it, the `@err` rate
  limit. Its timeout and decline compare times signed: the loop reads its
  clock before the console stamps that pass's lines. The framing is shared with the terminal player's later Wi-Fi and
  pairing setup (reserved verbs, `@hello` features).
- **Host mode** (`app/UsbViz` carries `HostLink`'s events out; `main.cpp`
  has the hooks). On `@hello ... viz`, never on USB power alone: the player
  pauses (`PlaybackController::pauseByComputer()`, which never starts
  anything and marks the pause the computer's: as after the sleep timer's,
  the headphones' play doesn't resume it, since in-ear detection sends play
  as a bud goes back in), a
  test track the console started stops, the screen wakes and stays lit, the
  Dance tab comes up with "Dancing to your computer" at the bottom, the
  headphones' background search goes quiet (a burst under way finishes,
  then it rests) and the idle power-off counts it as busy. The taps are off; the tracker takes the computer's hops. It ends on
  `@bye`, 3 s without a valid line, USB unplugged, the listener's first touch
  outside the dancer or any button (the PWR key and the headphones' play key
  too: that touch or press does nothing else, and the computer is declined
  until it stops for 3 s), or the Dance tab going away. The player stays
  paused. One line on entry and one on exit (`[viz] on: ...`, `[viz] off
  (a touch): ...`); the 5 s `[dance]` line carries the session's counters
  and the clock's state in place of the output latency.
- **Cost.** Internal RAM: the serial receive buffer 256 B -> 1 KB (set
  before `M5.begin()`), the line buffer 256 B, `HostLink`/`HostClock` about
  0.6 KB: about 1.6 KB in all. No `IRAM_ATTR`. Since 0.12.0 a 2 KB
  **transmit buffer** too (`Serial.setTxBufferSize()`, before
  `M5.begin()`): without one every print blocked the loop until its
  bytes were in the UART's 128-byte FIFO, 87 us a byte, so a tap's two
  `[touch]` lines and its `[ui] library: play ...` held the loop 20-30 ms
  in the middle of frames; now the UART's interrupt drains the buffer and
  a print waits only once 180 ms of output is queued.
- **The reference sender** (`tools/usb_viz.py`, Python 3 + pyserial): a
  float32 port of `HopFrontEnd` and `ClickGen` (bit-exact on
  `test/test_hop_feed/hop_golden.h`, which `--selftest` checks), the session
  (`@hello` every second until `@ok`, a new session after a reboot,
  nothing written from the ROM's boot lines until the firmware's banner), hops
  paced to a virtual play clock, `@c` at 10 Hz, `@bye` on the way out.
  Silent unless `--play`. It opens the port with DTR and RTS low and writes
  only through a guard that refuses anything but a whole `@` line.
  `--measure` asks for the Core2's `[beat]` log and scores it against the
  click track's beats (by the epoch each line names; lines stamped as they
  arrive, not when a read times out); `--dry-run` prints the lines with a fake Core2
  answering. Its tests (`tools/test_usb_viz.py`, `python -m unittest`) run the
  session in virtual time.
- **On the device** (October 2026): lock 2.5-2.9 s and a median phase
  error of 1.9-2.8 ms on click tracks at 44.1 and 48 kHz, the tap path's
  own numbers; 0 gaps with the 1 KB buffer; bad lines answered `@err` with
  no console command run; a reset mid-session back to dancing in ~8 s
  ([USB-VISUALIZER.md](USB-VISUALIZER.md#checked-on-the-device-october-2026)).

## Host status

The terminal player's MP3 Player tab asks the running firmware, over the
same USB serial port and the same `@` lines as the visualizer, without a
reset and without a session, about the board ([HOST-STATUS.md](HOST-STATUS.md)):
`@status` (one line at once, from what the firmware holds: the version,
the card's kind, size and free space, the library's tracks, the battery,
the player's state, the card's id and commit from the root the boot read,
whether the clock is set, the paired headphones), `@count` (the card's free
clusters counted once, on request: Storage, "The free space"),
`@identify <label>` (a full-screen "This one" banner for 5 s and a buzz,
to tell two boards apart), `@time [<unix-ms>]` (the board's clock, or
set it) and `@format` (the question that formats the card, on the
board's screen: the listener answers it there; Storage, "Formatting in
the player"). `HostLink` routes them (in a session or not,
declined or not, and none keeps a session alive or a decline going);
`app/HostQuery` answers, with `lib/core/HostStatus` (the line, the FSINFO
rule, the label's rule), `lib/core/FreeCount` and `storage/CardSpace` (the
count), `Ui::identify()` (the banner: drawn over everything, then the
UI's own drawing gated as while the screen is dark, everything drawn again
when it goes), and `app/BoardClock` over `lib/core/WallClock` and `lib/core/RtcSync`
(the clock: the RTC, a BM8563, read at the boot with its voltage-low
flag, believed when the time it keeps is one this player set (NVS
`clock`/`set`: a factory's or another firmware's time isn't), and made
exact at its next tick, caught from the loop with the phase
the last `@time` measured; a `@time` sets the clock at once and writes the
RTC on its next second; the time is that plus the board's monotonic ms,
and `boardclock::now()` is how the firmware reads it). Older firmware answers
`@err 7 status`, and before 0.14.0 `@err 7 time` and `@err 7 format`.

## Storage

`LocalStorage` mounts the SD card (shared SPI bus with the LCD, asked for 25 MHz, which the SPI driver runs at 20: [SWAP-MODE.md](SWAP-MODE.md) section 7) if one
is present, otherwise the 3.8 MB LittleFS partition ([Flash layout](#flash-layout)). It walks `/music` for
the library (up to 8 folders deep, no cap, hidden names skipped) through the
VFS's `readdir`, which names each entry and says whether it's a folder, rather
than Arduino's `File::openNextFile()`, which opens every entry and so searches
its directory again for each file (the UI spike measured that walk at ~5.7 ms a
file). The player's own files live in `/.player` on the same volume:
`library.idx` (the index's cache), `queue.txt`, `opus.idx` (the Opus open
cache: what an open learnt about each `.opus` file, so the next open of it
is one read; OPUS.md section 10) and `thumbs/` (the album covers'
thumbnails, below); on the card also `tags.bin` and its journals
`tags.jnl` and `walk.jnl` (the device's tag records: docs/METADATA.md
3.3.2), `device.txt` (what this firmware reads, for the transfer software:
METADATA.md 2.15), `plays.jnl` and `plays.1.jnl` (the play log, below),
`stats.bin` and the base file it names, `stats-<gen>.bin` (the listening
stats, below; `stats.tmp` during a save, `stats.bad` a corrupt one set
aside) and, for one boot, `build.req` (a library build deferred to the next
boot). The transfer software's `/.mstream` (its root, its tags file, its
AutoDJ index, its thumbnails) is read, never written, but for the root's
ACKS section, which the play log trims by.

**The play log** (`/.player/plays.jnl`, METADATA.md 2.20; lib/core
`PlayLog`, host-tested in test_play_log against tools/playlog.py's
goldens; `app/PlayHistory`): one 80-byte slot for each play of a card
file under `/music`, which the transfer software reads in a card reader
and reports to the listener's mStream. `PlaybackController` says when a
play begins (a start from 0:00 or a start point, a gapless join heard)
and how it ends (completed, skipped, stopped: `setPlays()`); the
`Tracker` counts the audio played from the backend's position each pass
(pauses and a seek's jump left out) and the pauses. At its end the play
waits; the loop writes it when `WriteGate` lets it (not from 5 s before
the heard track's end to 2 s after the next one's start, not during a
seek or a start's refill, not with the ring under half, not within 5 s of
an underrun, not while a list moves or a finger is
anywhere on the glass, nor while the Library's search works, the write
being on the loop that draws the list's frames and answers the finger;
the loop's one rule for its own card writes, "The loop's pass" above):
the file's size and FAT time (`f_stat`), its start from the
board's clock (`boardclock::at()`; 0 while unset), the seq in NVS
("plays"/"seq") first, then one append and its `f_sync`, rotating into
`plays.1.jnl` at 6,553 slots with a drop note when plays no software read
go. A play the card fails (its `f_stat`, its append) isn't lost at once:
it stays first in line (`Outbox`) and is tried again 5 s later or at the
card's remount, three tries in all, the journal's same slot each time
(`Journal::again()`: its seq, its bytes; one whose write had landed is
found at the log's end and written over itself there, then synced),
nothing behind it written
meanwhile; 32 plays can wait (a run of tracks of 7 s or less never opens
the gate). At boot: NVS's epoch ("plays"/"epoch": a new random one when NVS has
none), the cut-rename rule (`plays.xl1` to `plays.xl9`), then a scan of
the log's files a few reads a pass (the boot rules for the seq and the
boot count; the trim of the files the root's ACKS acknowledges whole:
the root is read with the board's id, its ACKS rows kept first). The same
card mounted again (`stepCardGuard()`): the cut-rename rule again, and
before the boot's first slot the scan again from its start. The next
seq also takes the seq the root's ACKS holds for this board and epoch,
and with the listening stats their MARK's (METADATA.md 2.20.4: a log
trimmed behind an NVS put back never reuses a seq). With the listening
stats (below; the journal's `Folds`, null without them): the scan reads a
new epoch's files too (0.14.0's read nothing on a new epoch with no
ACKS), each file opened so that one the card failed to give whole is
known (no stats save that session); a file is trimmed only once the
stats on the card hold its plays as well; and a rotation saves the stats
first when `plays.1.jnl` holds a play they don't.
Before every orderly power-off and restart, after the settings the taps
queued (`lib/core/OrderlyEnd`, main.cpp's `endInOrder()`), the open play
ends, stopped, and is written (`PlayHistory::flush()`: the idle power-off,
the CPU speed's restart, `restartNow()`): each play waiting once, in
order, until the card fails one or 3 s are up
(`PlayHistory::kFlushBudgetMs`), so the end never waits on a card gone
bad. Log lines: `[plays] ...`, one per slot with the time its write took.

**The listening stats** (`/.player/stats.bin` and the base it names;
[LISTENING-STATS.md](LISTENING-STATS.md), METADATA.md 3.11; that plan's
S1, reworked by its 5.14: counted and saved; on the screen since S3b,
the UI's Library paragraph below):
every play on the card, from every player that wrote its log, counted
from the play log into one card container. RAM holds a fixed few
kilobytes; the aggregate lives in `stats.bin` alone, and each save merges
the plays since the last into it as it streams. lib/core `StatsFold` is
the fold (HEAD's totals; MARK, the highest seq folded for each deviceId
and epoch, kept for good; the records: up to 40 slots folded since the
last save; past them, a boot's overflow in chunks), `StatsFile` the
card's files (the read and its verdicts; the save, a counting pass and a
writing pass over `stats.bin`'s HOUR, DAYS, RCNT and TRKD merged with the
records; the compaction into a new base, three sorted streams; and
`stats-<gen>.bin`), `StatsGlue` the session's rules and the journal's
`Folds`: each host-tested against tools/statsref.py's fixtures and
sessions (test_stats_fold, test_stats_file, and test_stats_store through
the real journal, tracker and outbox). `app/ListeningStats`, a member of
`app/PlayHistory`, is the firmware's side. The read is in
`PlayHistory::begin()`, before the journal's: `stats.bin` read whole in
one pass, each section's CRC and order checked as it streams, HEAD and
MARK kept, the rest not; its base read whole; a card fault read again
after 100, 300 and 1,000 ms (a remount's read once, at the boot's scan's
next piece). Unread, or a newer stats firmware's, the stats are off this
session, and the log is trimmed by nothing (no MARK known); corrupt
twice, it is set aside as `stats.bad` and counting starts again from the
log. The boot's scan folds each slot above the MARK it read, once, into
the records (40, in internal RAM); past them (a card a 0.14.0 player used, or a session whose
saves failed) into overflow chunks, at most 16 for a full log, in one
arena carved at the top of PSRAM's largest free block (64 KB kept free
with it carved, the free block above it closed by caps until the save:
LISTENING-STATS 5.14's fix A). Each play
written is folded live into the records (RAM only: no card write for a
play but its slot). Saves: at the scan's end, inside `finishScan()`
before its trim (the only one that may compact, and only at the update
step's safe point; with an overflow whose save failed, tried again 100,
300 and 1,000 ms apart, four tries, before the session is behind its
log); the records' save, once the records number 24, at a pass the write
gate lets through, before that pass's slot (behind a library update's
fence only at 40; never in the orderly end's flush); before a rotation
deletes a `plays.1.jnl` holding plays the card's stats don't (in that
flush only with 1 s of its 3 s left); and the console's `Hs`. Each is the
queue's commit: `stats.tmp` written in pieces ending on the file's 4 KB
boundaries, its size checked, then the rename; a tmp whose rename the
card refused is held (the records it took are in it) and promoted at the
next save. No free space is asked for first: on a card with one free
cluster each failed try after the first held the loop about 5.3 s on
the device before #63 (FatFs's search for `stats.tmp`'s clusters reads
the whole FAT: LISTENING-STATS 5.14's B2); with #63's hole hint
(METADATA.md 3.2.4) each took 98-191 ms (the plan's visit B, 2026-11-19);
the first allocation after a computer filled the card still walks the
FAT once a mount (5,523 ms), and a few free clusters far apart or a free
count not known stay uncured, by code (LISTENING-STATS 13's "A nearly
full card"; a save doesn't check free space first: the owner's call, settled 2026-11-19). A save is refused with the card away
or another card in the slot, after a log file not read whole, once the card's `stats.bin` is no
longer the copy this RAM stands on (another player had the card: its
stats aren't saved over), and once the session is behind its log (the
41st record with a save that didn't land, the boot's overflow unsaved, a
held tmp lost, a section of `stats.bin` damaged under the session): the
next boot folds what the log still holds, and a rotation meanwhile loses
those in `plays.1.jnl` to the stats. With nothing new a save writes
nothing. A library update costs the stats nothing: no save, no give-back,
no read after it. But the boot's scan doesn't begin while an update is
asked, and once it has begun an update asked waits for its blocks (the
ranges' block, the overflow), Auto DJ's join doesn't begin while they are
held, and a track's start waits while overflow chunks are held (a start
from a pause, a stop or a wait; a track following one playing isn't
held). Log lines: `[listen] ...` (the read, each save with its ms and
bytes or why not, the boot's fold at the scan's end, the overflow's
tries); `[play] the start waits for the listening stats ...`; the
console's `H` commands (README). (As first built, 2026-11-11, the stats
held their aggregate in PSRAM, 62-195 KB, and gave it back during each
library update; S1's device round 2 found the blocks carved again after
each update moved the decoders' long-lived blocks: the plan's 5.14.)

**FatFs itself, for the card's records** (`storage/CardFat`, METADATA.md
3.8): the validation walk lists `/music` with `f_readdir`, whose `FILINFO`
carries each file's size and FAT time in the same directory read (the
POSIX walk needs a `stat()` per file for those), and the device's records,
`library.idx` and `device.txt` are written through N4's file interface over
FatFs, which gives a file's first cluster (2.12.6's cut-rename rule). Paths
name the SD library's FatFs drive (`"0:/music/..."`); the `FIL`s, `FF_DIR`
and `FILINFO` are in PSRAM (a `FIL` is about 4.1 KB here). Auto DJ keeps
its index open the same way, one `FatFile` from the boot on (`app/AutoDj`),
so a slot is one read (512 bytes at the writers' default) on the raw
path, never through the VFS or the card worker ([AUTODJ.md](AUTODJ.md);
AUTODJ-INDEX.md 11.3). The decoder, the queue and the covers keep the
VFS: both reach the one FatFs volume under its lock. What reaches the
card is card commands, and FatFs makes one of a
single sector of every partial sector (through the file's one-sector buffer,
read first when it is inside the file) and one of several whole sectors when
a read or a write covers them from a sector's start. So `CardFat`'s
`FatFile` writes in pieces of at most 4 KB that end on the file's 4 KB
boundaries (`tagstore::writePiece()`), the device's records' writers end
their buffers on those boundaries too, and `cardcontract::Stream` refills
whole sectors from a sector's boundary: on 6c2a928 a compaction's card
writes and reads were every one a single sector (94 s a compaction at 20k;
22.5 s on average on 062bd1f with the screen dark, MEASURED, about half
of it card time and half the merge's own two passes; HIDX's sort now
reads its scratch 4 KB at a time in the buffers the merge left idle, 4
passes at 20k, 7 with no chunks), and `library.idx`'s save half
(METADATA.md 3.3.7, 3.4.2; `test_card_io` counts them on the host FatFs
model; each compaction's `[card] the compaction's time: …` line splits
its time on the device).

**A card that isn't FAT32.** The framework's FatFs is built without exFAT
and without GPT (`FF_FS_EXFAT 0`, `FF_LBA64 0`), so such a card doesn't
mount, and most cards of 64 GB and up come exFAT. When `SD.begin()` fails,
`LocalStorage` initialises the card through the same SD driver
(`sdcard_init()`, FatFs's `disk_initialize()`) and reads sector 0 raw;
`cardformat` (lib/core, host-tested in test_card_format on synthetic
sectors) says what it is: an exFAT boot sector at LBA 0, an MBR partition
of type 0x07 whose first sector is exFAT's ("EXFAT   ") or NTFS's, or a
GPT's protective MBR (a partition of type 0xEE). The no-card state of Now
Playing, the Library and the Queue then names it, one message per kind
(`uitext::cardMessage()`, the icon amber when a card is in):

| What the sectors say | Title | Lines | Try again's note |
|---|---|---|---|
| nothing read: no card | No microSD card | Insert a card with your music in /music, as /music/Artist/Album/01 - Title.mp3 | Still no card: is it all the way in? |
| exFAT | This card is exFAT | Format it FAT32 (MBR) on a computer, then put your music in /music and tap Try again. | Still exFAT: format it FAT32 (MBR) |
| NTFS | This card is NTFS | (the same) | Still NTFS: format it FAT32 (MBR) |
| GPT | This card uses GPT | Erase it on a computer as FAT32, with a Master Boot Record (MBR); then tap Try again. | Still GPT: erase it with an MBR |
| read, nothing recognised | Can't read this card | Unformatted, damaged, or not FAT32 (MBR)? Check it on a computer, then tap Try again. | Still can't read it: check it on a computer |

The last covers a blank or unformatted card, Linux's, and a FAT card that
failed to mount for another reason (a flaky contact, say), so it never says
"format it": that card may hold music a second Try again finds. Each but
"No microSD card" has a second button, Format..., the player's own format
(below), whose question for this last kind first sends the card to a
computer's disk check. GPT's text
uses macOS Disk Utility's words ("Master Boot Record" is its Scheme), since
a card a Mac erased whole is the usual GPT one. Try again reads the sectors
again when the card still doesn't mount, so its note follows what is in.
The texts are measured in test_ui_library; test_card_format checks that
each kind has its own. README's microSD section, the install page and the
release notes give the steps per computer (Windows 11's `format` since
KB5089549, FAT32 Format on Windows 10 or where `format` still refuses,
`diskpart` for a GPT card on Windows, Disk Utility or `diskutil`, `parted`
and `mkfs.fat` after an unmount). The log: `[storage] no card mounted; its first
sectors: exFAT: not FAT32 (MBR); the pages say "This card is exFAT" (<n>
ms)`. Console `uiFf`, `uiFt`, `uiFg` and `uiFu` show the exFAT, NTFS, GPT
and can't-read states without such a card (`uiFn`: no card).

**Never `format_if_empty`.** `SD.begin()`'s last argument stays false:
true makes the SD driver's `sdcard_mount()` run `f_mkfs(FM_ANY)` on any card
FatFs finds no FAT volume on (`FR_NO_FILESYSTEM`), which is every exFAT,
NTFS, GPT and blank card: someone's music wiped at boot without a word.
A card is formatted only when the listener confirms it, twice (a tap,
then a 2 s hold):

**Formatting in the player** (0.14.0; [HOST-STATUS.md, "@format"](HOST-STATUS.md#format)).
The no-card pages' Format... (a card that is in but isn't FAT32, or
can't be read), or a computer's `@format`, which can do no more than
bring up the same question: `Ui::askFormat()`'s two dialogs, "Format this
card?" (the whole card erased, even what the player can't read; a card
the player reads names its music, and a transfer that didn't finish on
it; a damaged card's "Check it on a computer first") and "Erase the
whole card?", whose red "Hold to erase" sits where the first one's
Cancel was and answers only to a finger kept on it 2 s (the Dialog's
hold mode, `lib/core/DialogTouch` and `HoldButton`: it fills meanwhile,
and a hint under the body says how from the start; a tap, a hold let go
or slid off, does nothing but turn the hint amber), with a settle for a
double tap (`lib/core/FormatAsk`, from the answering tap's own time).
The 2 s are the time the loop saw the finger there, pass by pass
(`Input::finger()`), not the clock's: no lift answers it, however late
it is read, and a loop that loses sight of the finger for over 0.5 s
ends the hold (a stall is no hold). And the finger is a hand's: the
console's scripted finger, on the same USB port as `@format`, taps the
first question and Cancel, and its hold answers nothing.
Cancel is the default: a tab, another dialog or screen, a minute with
no answer (each step's, over a hold under way too: `formatask::pass()`,
the loop's order). Format restarts the player
the CPU speed's orderly way (paused, the queue, the settings and the play log saved,
the headphones let go), with the card's identity (the guard's: its
size, the CRCs of sector 0 and of its first partition's first sector) in
RTC slow memory, which a restart keeps and a power cut doesn't; the next
boot formats that card before anything mounts it (`storage/CardFormatter`,
the boot screen's bar), and only that card, and only when that boot is
the restart that asked (a boot from a crash, a watchdog, a brown-out or
the reset button, which RTC memory can outlive too, drops the request:
`cardmkfs::take()`). The layout is
`lib/core/CardMkfs`'s (host-tested on ChaN's FatFs as the Core2 builds
it, `test_card_mkfs`): sector 0 an MBR with one partition of type 0x0C
from sector 8192 (4 MiB) to the card's end, the gap before it and the
card's last 64 sectors zeroed (nothing of a GPT left), then FatFs's own
`f_mkfs()` in that partition (FatFs's `VolToPart[]` set to it for the
call: ESP-IDF builds FatFs with `FF_MULTI_PARTITION`): FAT32, 2 FATs,
32 KB clusters from 2.16 GB up, the data area on a 4 MiB boundary, a
valid FSINFO count; its boot sector held back and written last, so a
format cut short leaves no FAT volume ("Can't read this card": format it
again); read back, then `/music`, `/.player` and `device.txt`. Then the
boot mounts it, a new card (`cid=-`). docs/METADATA.md 2.2 has the card
it leaves, for the transfer software.

**The card's size, not its free space.** About's "microSD card, <n> GB"
is `SD.cardSize()`: the sector count from the card's CSD that the SD driver
read at the mount and keeps, so About's 3 s refresh never touches the card.
It used to be `SD.totalBytes()`, which (like `usedBytes()`) is FatFs's
`f_getfree()`: on FAT32 it takes the free count the mount read from the
FSINFO sector, but a card whose count is unset (0xFFFFFFFF, "unknown") or
whose FSINFO is missing makes it count the free clusters, every FAT sector
(~244k reads on a 1 TB card: minutes, estimated), holding the volume's lock
throughout; the decode task's reads would fail after
`CONFIG_FATFS_TIMEOUT_MS` (10 s, `FR_TIMEOUT`) and the music stop. The size
shown is now the card's rather than the volume's data area, ~0.03% more on
a big card. The flash fallback's size is its partition's
(`esp_partition_find_first()`), not `LittleFS.totalBytes()`, which walks
the whole file system for a used count it throws away.

**The free space** is FatFs's own count (`FATFS::free_clst`), which the
mount takes from FAT32's FSINFO sector and FatFs then follows cluster by
cluster: `storage/CardSpace` reads it as a word, with no lock and no card
access, and only when it is a count (at most the volume's clusters: the
FSINFO rule). Otherwise it is unknown until a computer asks for one count
(`@count`, [HOST-STATUS.md](HOST-STATUS.md)): never at boot, never while
music plays, a 32 KB piece of the FAT per loop pass under FatFs's own
volume lock, exact although FatFs may write the FAT between two pieces
(the sector cache's wrapper reports every write, and FatFs's window is
read in place of the card's copy of the sector it holds changed). Its
result becomes FatFs's count, and FSINFO is marked to be written at
FatFs's next sync, as `f_getfree()` does after its own count, so the
next mount knows it at once. The WiFi sync's "does it fit?" will ask the
same.

**The PSRAM sector cache.** FatFs here has no
relative paths (`FF_FS_RPATH 0`) and the SD driver caches nothing, so every
open, stat and opendir reads its path's folders again from the root, one
sector per card transaction: about 58 card reads per open on a card of the
user's shape (a `/music` of 705 artists is 102 sectors), and a walk of 20k
files about 150,000 (90-150 s). `lib/core/SectorCache` keeps single 512 B
sectors (FatFs's folders and FAT) in a 256-sector LRU (128 KB of PSRAM);
multi-sector reads, file data, bypass it; writes go through to the card,
refreshing the cached sectors they cover (dropping them if the write
failed); a TRIM invalidates its range and a mount clears it. With it an
open is about 3.5 card reads and the walk about 7,300. Host-tested against
a reference model (test_sector_cache) and under ChaN's FatFs R0.15 on RAM
disks (test_fat_model; `test/support/fatfs`, configured as the Core2 builds
it, host only); `tools/fatmodel.py` measures it on tools/synthcard.py's
card. `storage/SectorDisk` puts it under the SD card right after the mount
(METADATA.md 3.2.4, 3.8): a diskio driver that forwards to the SD library's
own (`ff_sd_read` and the rest) through the cache, registered after
`SD.begin()` (which registers the stock one) and before the audio starts;
FatFs's volume lock serialises it. Its rules are `lib/core/CachedDrive`'s,
host-tested on their own and under FatFs: `disk_initialize` clears the
cache (FatFs mounts the volume again by itself once a card stopped
answering: pulled or swapped while on, with no card-detect, the next card
mustn't get the last one's FAT and folders), `CTRL_TRIM` invalidates the
freed range (and, on a nearly full card, points FatFs's next search for a
free cluster at it: `lib/core/HoleHint`, METADATA.md 3.2.4 "The hole hint";
with one free cluster that search read the whole FAT, 5.6 s for a queue
save after a write that took and freed that cluster), a write with the
cache off drops the sectors it wrote, and a
write the card refused is written again once. The clear alone doesn't make
a swap safe: everything the player holds in RAM is still the old card's.
So the wrapper also keeps the card's identity at the mount (its size, the
CRC-32 of sector 0 and of its FAT boot sector) and compares the card at
every remount: another card is write-protected until a restart (its
status says `STA_PROTECT`, so FatFs refuses every write, the call that
found it included), and the loop restarts ("Another card: restarting");
the same card put back has its records opened again (the session's scan
and update state kept), or the player restarts if a card job was under
way. Each restart waits for the card worker's step under way (at most 5
s) and holds the SPI bus (`PowerSettings::restart()`): a CPU reset leaves
the card powered, and one cut mid-transfer would stay in its data phase
for the next boot's CMD0 (METADATA.md 3.8, "The card's guard"). Under it
is the SD library's driver, from `lib/SD`: the framework's copy with
`sd_diskio.cpp` patched, because arduino-esp32 3.3.12's busy wait took a
byte of the card's busy line for "ready" and its writes sent their status
command to a card still programming, so about one write in a few thousand
failed with `token error` (the device run's walks; METADATA.md 3.8, "The
SD driver"; lib/SD/README.md).
The console's `gc` prints its counts (hits, misses, the card's reads and
their time, the mounts); `gc0` and `gc1` turn it off and on for the device
batch's A/B, `gc2` checks every hit against the card (each prints the
counts up to the switch, then they start again); `gl` is L0's bench
(METADATA.md 6.3.1). A build with `MSTREAM_SECTOR_CACHE=0` leaves it out.

## The board guard

The firmware assumes a Core2 everywhere (pins, power chip, panel, speaker).
`board::requireCore2()` (app/BoardGuard), right after `M5.begin()`: when
`M5.getBoard()` isn't `board_M5StackCore2` (any Core2: the AXP192 units and
the AXP2101 v1.1), it draws "This firmware is for the M5Stack Core2" and
"found: <board>" on whatever display M5Unified gave that board, logs it
(with the power chip), and stops there, before the SD card, the audio and
Bluetooth start: a loop that sleeps and repeats the log line every 10 s,
never a reboot loop. With a power chip M5Unified drives (an AXP192 or
AXP2101: a Tough, or a misread Core2) it powers off after a minute on
battery, so a stopped unit doesn't drain it; on USB it stays on.

- **The screen's text** is in UiText, in Font2 (M5GFX's bitmap font: the
  VLW fonts need PSRAM, which a Basic lacks), one line per piece with no
  wrap on a 320 px display; test_ui_library measures every line at Font2's
  widest glyph per character, the "found:" line with the longest board
  name BoardGuard allows (a static_assert there). A narrower display (a
  StickC) gets the 6x8 font, wrapped.
- **A Core2 M5GFX misreads** (both rare): with a module on the M-Bus that
  answers at I2C 0x2E, the Tough's touch address, it reads as a Tough
  (the screen adds "A Core2? Take off its modules."); when its panel
  doesn't answer the probe at boot, M5Unified guesses a TimerCam from the
  ESP32's package, and there is no display (the log says to power it off
  and on). The guard stops both: neither could be used as it was (the
  Tough's touch driver, no screen), and a Tough is told apart from a
  misread Core2 by nothing M5Unified offers.

## The LCD's setup check

`board::checkLcd()` (app/BoardLcd), right after the board guard and before
the card is mounted (they share the bus), asks the panel whether its
display is on (Read Display Power Mode, 0Ah; lib/core `LcdPowerMode`,
host-tested). When it isn't, it sends the panel's whole setup again. On
every other start it is one register read, and logs nothing.

- **What it mends.** A restart doesn't cut the LCD's power, and its reset
  line is the power chip's, not the ESP32's: `M5.begin()` resets it, then
  sends its setup. A panel reset while it is showing reloads its registers
  from its own memory (the ILI9342E's datasheet, 12.4: up to 120 ms), and a
  setup sent meanwhile is wiped as that ends. M5GFX 0.2.30 waits 10 ms, then
  for two registers to read back as it wrote them, which they do during the
  reload too. What is left looks like a dead Core2: the backlight comes on
  and the UI runs, drawn in the panel's memory (a screenshot shows it), with
  nothing on the glass, for the display was never turned on (the screen's
  wakes only send the sleep-out). Any restart with the screen on can do it:
  a card found, or another card in the slot, a format, a new CPU speed, the
  reset button, an update over USB. One with the screen off is fine: the
  panel is asleep, and has no such reload. So is the one straight after a
  lost setup (the wipe leaves the panel asleep), but not once the screen has
  gone off and come on again.
- **Measured** on the Core2 it was found on (2026-12-30; AXP192, ILI9342E,
  0.16.0), the LCD's registers read from the ROM bootloader, where a reset
  of the ESP32 leaves them as they were: 16 of 16 restarts with the panel
  awake left the display off, and 9 of 9 with it asleep were fine. Four of
  the player's own restarts in a row, the screen on: blank, fine, blank,
  fine. Two registers written 10 ms after the reset read back at once, and
  were wiped 17.3-18.4 ms after it (8 times of 8).
- **With the check**, on the same Core2: 19 of 19 restarts with the panel
  awake came up with the display on, each after one resend: 12 by the reset
  line, the registers read as above and every one as `M5.begin()` sets it;
  two whole boots and five of the player's own restarts, by the scan's
  answer. The setup was still whole after the screen had gone off and come
  on again. With the panel asleep, 5 of 5 needed nothing sent.
- **What it sends** is `M5.begin()`'s, without the reset (so there is no
  reload to lose it in), the clear and the touch controller: 121 ms, nearly
  all of it the wait after the sleep-out, the backlight off meanwhile; at
  most twice.
- **In a log**: `[lcd] the panel lost its setup in the restart (asleep, the
  display off: 0Ah 08h): sent again in 121 ms, the display on (1Ch)`.
  A build without the check has a sign of it too: `[ui] panel scan: not
  readable (240 samples, 0 wraps)`, on a Core2 whose other starts have a
  scan.
- **Which units.** "Some ILI9342E panels", every second reset, say M5GFX's
  notes: the one it was measured on there was done 7 ms after the reset,
  before M5GFX's 10. The Core2 v1.3 behind the other figures here has an
  ILI9342C and never showed it. The check was NOT RUN on that panel: its
  starts should have no `[lcd]` line.
- **Upstream**: M5GFX 0.3.1 waits 122 ms after such a reset (its #440). The
  pin stays at 0.2.30 for now: 0.3.0 renumbered the rotations and rewrote
  the board detection. After that update the check should find nothing.
- **Not covered**: a reload that ends while the setup is going out (some
  0.2 ms) could take its start (the voltages, the gamma) and leave its end
  (the display on). By reasoning only: never seen.

## Flash layout

The 16 MB flash, as `partitions.csv` lays it out. **The table can never
change after the first release**: an OTA update rewrites an app slot, never
the table at 0x8000, so every unit keeps the layout it was installed with.

| Offset | Size | What | Why there |
|---|---|---|---|
| 0x1000 | ~24 KB | bootloader | fixed by the ESP32 |
| 0x8000 | 3 KB | partition table | fixed (the bootloader looks there) |
| 0x9000 | 20 KB | *unused* | the old NVS; a merged image pads it with 0xFF |
| 0xE000 | 8 KB | `otadata` | where the merged image writes `boot_app0.bin` |
| 0x10000 | 6 MB | `ota_0` | where the merged image and `upload` write the app |
| 0x610000 | 6 MB | `ota_1` | the second slot, for WiFi updates from mStream |
| 0xC10000 | 64 KB | `nvs` | above anything a merged image reaches |
| 0xC20000 | 3.8 MB | `spiffs` (LittleFS) | the rest; label kept for `LittleFS.begin()` and uploadfs |
| 0xFF0000 | 64 KB | `coredump` | crash evidence across resets |

- **Single-file installs keep the settings.** pioarduino's merged
  `firmware.factory.bin` (bootloader, table, `boot_app0.bin`, app) is what a
  web installer, M5Burner or `esptool write-flash 0x0` writes. It is 0xFF
  wherever it has nothing, so it erased whatever it covered: with NVS at
  0x9000, as before, every such install wiped the settings, the touch
  calibration, the Bluetooth pairing and bond, and the resume point. NVS
  now sits above both app slots, so no image of an app that fits ota_0 can
  reach it, and it grew to 64 KB (16 pages) while it could.
- **Two slots for later.** `boot_app0.bin` is an otadata with one entry,
  sequence 1 with no state (0xFFFFFFFF, `ESP_OTA_IMG_UNDEFINED`), which the
  bootloader reads as ota_0: the slot the image just wrote, even on a unit
  that had moved to ota_1 by OTA (`upload` writes it too). An OTA update
  writes the slot that isn't running and switches otadata. 6 MB each: the
  app is 4,333,743 B on 2026-11-06 (68.9 % of its slot by the build's
  count, the app 70 % by flash_guard's; the mood filters' S0-S3 22,180 B
  of it: S3's editor and first row 15,292 B), and WiFi, HTTP and TLS are still to come (and the IRAM work
  they need, [Build notes](#build-notes)).
- **LittleFS shrank** from ~11.9 MB to 3.8 MB: it only holds test audio when
  no SD card is in (`tools/make_test_audio.py` reads its size from the table).
- **Old bytes where NVS and LittleFS now sit** (a unit moved from the old
  layout, or from other firmware, without an erase). NVS takes a page it
  can't read (a bad header CRC) as corrupt and erases it before use;
  Arduino's `initArduino()` also erases the whole partition on
  `NO_FREE_PAGES` / `NEW_VERSION_FOUND`, and `setup()` starts with
  `ensureNvs()`, which erases and retries on any other failure (not out of
  memory or no partition) before the first `Preferences` read, logging
  `[nvs] ...` when it did. LittleFS finds no superblock at 0xC20000,
  so `LittleFS.begin(true)` formats it at the first mount.
- **The build checks it.** `tools/flash_guard.py` (a post-script) runs on
  every build and before every upload, after the merge. It reads the table
  from the build's `partitions.bin` and fails the build if
  `firmware.factory.bin` is missing or stale (pioarduino's merge only
  prints a message when esptool fails) or doesn't hold this build's table
  and app; if otadata, ota_0 or ota_1 is missing or not where the merged
  image writes, or a factory app is there; if the `nvs` or `spiffs` label
  is missing; if anything a merged image writes reaches NVS; or if the app
  fills more than 90 % of its slot (a warning from 80 %). A build ends
  with `flash_guard: ok: app 2.12 MB = 35% of the 6.00 MB slot; ...`.
  It also makes `firmware.bin` depend on the merged pieces: pioarduino
  merges in a post-action of `firmware.bin`, which a table-only change
  didn't rebuild, so the merged image kept the old table (found while
  testing the guard with the old table put back).
- **On the device.** The boot log's first `[flash]` line names the running
  slot, its OTA state (`undefined` after a serial or single-file install:
  `boot_app0.bin`'s entry) and the next update slot
  (`esp_ota_get_running_partition()`, `esp_ota_get_next_update_partition()`);
  the console's `L` prints the table as flashed (`esp_partition_find()`),
  which slot boots next, the running app's version
  ([Versions](#versions)), and how full NVS is.
- **Rollback, for the OTA work.** The prebuilt bootloader has
  `CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE`, and Arduino's `initArduino()`
  (before `setup()`) marks a freshly updated app valid at once: the weak
  `verifyRollbackLater()` returns false and the weak `verifyOta()` true.
  That is left as it is for now (serial and single-file installs leave the
  state undefined, which the bootloader never rolls back, so there is
  nothing to verify yet). The OTA work should
  override `verifyRollbackLater()` to return true and call
  `esp_ota_mark_app_valid_cancel_rollback()` once the new app has shown it
  works (the UI up, audio started, the next sync reachable), so a build that
  crashes at boot rolls back to the old slot by itself.

### NVS: the rules

What the firmware keeps in NVS survives every update (it sits above
anything an image writes), so its layout is versioned like a file format.
The schema number is `"meta"/"schema"`, a u16 (`nvslayout` in lib/core,
host-tested in test_nvs_layout; `app/NvsSchema`). At every boot, right
after `ensureNvs()` and before anything else reads NVS, it is checked:
absent (a fresh NVS, or v0.5.0-beta.1's, which had no number and whose
layout is schema 1's) it is written; older, `migrate(from, to)` runs and
then the number is written (a failed step leaves the old number, so the next
boot tries again); newer (a downgrade) it is left alone. The boot log says
which (`[nvs] schema 2`; once, on a unit from before it, `[nvs] schema 1 ->
2: migrated`). Schema 1 is v0.5.0's layout, which is
beta.1's plus one blob that its own version byte covers, not the number:
the resume point (`queue`/`resume`) is beta.1's 20-byte form (version
0) until v0.5.0 first saves, then version 1's 24 bytes, and since its
resume anchor (SEEK.md section 5.2) version 2's 64 bytes. So a schema-1
unit holds any of the three, and every reader of schema 1 (and any
`migrate(1, ...)` step) must take them all. Schema 2 (from 0.7.0) is
schema 1's keys and `queue`/`repeat`, the repeat mode (a u8: 0 Off, 1 All,
2 One; [QUEUE-MODES.md](QUEUE-MODES.md) section 3.6): a new key is a layout
change, so the number moved. Its `migrate(1, 2)` step, the first, does
nothing: an absent key reads as Off. Older firmware leaves a schema-2 NVS
as it is (`... newer than this firmware's 1 (a downgrade)`), never reads
the key, and its queue wraps at the end as it always did. Schema 3 (from
0.10.0) is schema 2's keys and `ui`/`lang`, the UI's language (a BCP-47
tag: [I18N.md](I18N.md), phase 3). Its `migrate(2, 3)` step (and from 1)
writes "en" there when there is none, so an updated unit stays in English
and never gets the first boot's language picker, which is a fresh NVS's
alone (no `schema` key, no step). 0.9.0 leaves a schema-3 NVS as it is,
never reads `lang` (it draws English) and keeps every other setting; back
on 0.10.0 the language is still there. Schema 4 (from 0.11.0) is schema
3's keys and the `autodj` namespace, Auto DJ's switch and settings: four
u8s, `on` (1 on), `mode` (0 Follow the vibe, 1 Stay on seed), `floor`
(Match strictness in percent: 55, 60, 65, 70 or 75) and `match` (bit 0
BPM continuity, bit 1 Harmonic mixing), each queued when it changes and
written once the taps rest (`app/AutoDjStore` through `app/NvsLater`,
[AUTODJ.md](AUTODJ.md)). Its `migrate(3, 4)`
step does nothing: an absent key, or a value this firmware doesn't take,
reads as its default (off, Follow the vibe, 55 %, both off). 0.10.0
leaves a schema-4 NVS as it is and never reads the namespace. Schema 5
(from 0.13.0) is schema 4's keys and `autodj`/`moods`, Auto DJ's mood
filter (a u16, its 11 bits: [MOOD-FILTERS.md](MOOD-FILTERS.md) 4.6, 5.4),
written with the other four. Its `migrate(4, 5)` step does nothing (no
key, or a value that isn't a filter: none), and 0.12.0 leaves a schema-5
NVS as it is, never reading the key (its picks unfiltered). Schema 6 is
schema 5's keys and what 0.14.0 adds, three things released together, so
they share the number: one paragraph, no bump between them. First,
`screen`/`touch_off`, **Touch when off** (a u8, `ScreenPower::OffTouch`'s
index: 0 Nothing, 1 Wake, 2 Track; [ENERGY.md](ENERGY.md) item 2), queued
and written once the taps rest: no key (every unit before it), or a value
this firmware doesn't know, reads as Nothing, the default the update
brings (`nvslayout::offTouchFrom()`), so an updated unit's touch no
longer wakes its off screen: the user's choice, the PWR key does. Second,
the `plays` namespace, the play log's ids ([METADATA.md](METADATA.md)
2.20.4; `app/PlayHistory`): `epoch` (a u64, a random value other than 0,
drawn whenever there is none), `seq` (a u32, the last seq a slot used,
written before the slot) and `boots` (a u32, the boot count of that
epoch, written at each boot). A new epoch writes `seq` and `boots` first
and `epoch` last; an NVS erase drops the three, and the next boot's new
epoch keeps the plays' ids new to mStream. Third, the `clock` namespace:
`phase`, an i32, how many ms after the true seconds the RTC's own begin,
measured by the last `@time`'s write and added at every boot's catch of
the RTC's tick ([HOST-STATUS.md](HOST-STATUS.md), "@time";
`app/BoardClock`). It is removed just before a `@time` writes the RTC and
written once the chip's tick is caught; absent (no `@time` yet, a restart
between the two, an NVS erase), the boots add none. And `set`, a u8: 1
once a `@time`'s write of the RTC was read back as the time written, so
the time the chip keeps is one this player set (written once, never
removed). Without it the boot takes the RTC's time for the factory's or
another firmware's (M5's own keep local time, hours off read as UTC; its
voltage-low flag clear and its date fine all the same) and leaves the
clock unset until a `@time`: `nvslayout::clockOursFrom()`,
`wallclock::Boot::Foreign`. A kept `phase` stands for it (a phase is
written only after such a write), which is what a unit that ran PR
#27's builds has. The `migrate(5, 6)`
step does nothing for any of them: no `touch_off` is Nothing, no epoch
has the first boot draw one, no phase adds none, no `set` (and no phase)
is a clock unset until the tab's `@time`, once. 0.13.0 leaves a schema-6
NVS as it is and never reads the key or the two namespaces: back on it, a
touch wakes the screen again, no log is kept and the RTC is read to the
second. The card transfer's development builds (PR #27, before it was
merged with schema 6) wrote `plays` and `clock` under the number 5, which
0.13.0 then released without them: a unit that ran one holds a schema-5
NVS with those keys and no `moods`. It takes the step from 5 to 6 as a
0.13.0 unit does, and every key reads as it was written (its epoch, seq,
boot count and phase kept, the phase standing for `set`, which those
builds didn't write; no mood filter: `test_nvs_layout`'s matrix has
it). Schema 7 is schema 6's keys and what the release after 0.15.0 adds,
two things in one release, so they share the number as schema 6's three
do. First, `ui`/`search_keys`, **Search keys**
(a u8, `searchboards::Board`'s number: 0 Letters, 1 Phone, 2 Smart, 3
QWERTY), queued and written once the taps rest, read once at boot
(main.cpp's `loadSearchKeys()`): no key (every unit before it), or a
value this firmware doesn't know, reads as Letters
(`nvslayout::searchKeysFrom()`), the letter grid the search had before
the setting. Second, `eq`/`setting`, the **Equalizer** (a u32,
`eqcurve::packSetting()`: the preset in bits 0-3, the listener's own
curve 5 bits a band from bit 4, a marker in bit 29; [EQ.md](EQ.md)
section 7), queued with the other settings and read once at boot
(`app/EqSettings`): no key, or a word this firmware can't read (a later
one's preset or bits), reads as Off (`nvslayout::eqFrom()`). The
`migrate(6, 7)` step does nothing for either; 0.15.0 leaves a schema-7
NVS as it is and never reads the keys (it has no search and no
equalizer), and back here they are as they were. The equalizer was merged
after the search keys, so a build of main from between the two wrote 7
with no `eq`: the same number, the equalizer off. 0.16.0 released
schema 7. Schema 8 is schema 7's keys and what the release after 0.16.0
adds: `ui`/`lib_view`, the **Library's view** (a u8, the root's
`LibrarySegment`: 0 Artists, 1 Albums, 2 Folders, 3 Playlists; 3 came
with the playlists' step 2a, 2026-12-08, before 0.17.0 was cut, so
schema 8 was never released without it and takes no new number: a build
of main from between the two reads 3 as Artists), queued when a view
tile is picked (the playlists design's B: the root header's view pill
opens the tiles) and read once at boot (`Ui::begin()`): no key, or a
value this firmware doesn't know (a later one's view), reads as Artists
(`nvslayout::libraryViewFrom()`), where every boot opened the Library
before. Now Playing's Go to artist / album / folder moves the root
without saving it (a jump, not a choice). The `migrate(7, 8)` step does
nothing; 0.16.0 leaves a schema-8 NVS as it is and never reads the key
(it opens on Artists), and back here the view is as it was. The
listening stats' S6 (`clock`/`tz`, the time zone, an i16:
[LISTENING-STATS.md](LISTENING-STATS.md) 5.10), not merged yet, needs a
number too: 8 if it ships in the release after 0.16.0 as well, else the
next one, 9.
The rules:

- **Never reuse a key name** (or a namespace) for anything else, even after
  the key is gone: an old unit may still hold the old value under it. A
  new meaning gets a new name; a retired key is removed by a migration
  step, and its name stays retired.
- **Bump the schema for any layout change**: a key's type, size or
  meaning, a blob's fields, a key moved between namespaces. Add the step
  to `migrate()`; a step must leave NVS readable by the firmware that wrote
  the old layout where it can (a downgrade happens). The one exception is
  the next rule's: a blob that carries its own version byte may gain a
  version without a bump, as long as readers keep reading every older
  version; the schema text says which versions it allows.
- **Blobs carry their own version** and are read by size and version, old
  ones too: the touch calibration (`"TCAL"`, a version byte) and the resume
  point (a version byte first: version 2, 64 bytes, with its anchor;
  v0.5.0's version 1, 24 bytes, and beta.1's unversioned 20 bytes are
  still read, without an anchor; anything else is ignored, as if none were
  saved). A downgrade loses what it can't read: v0.5.0 reads only versions
  0 and 1, and beta.1 only the 20-byte form, so going back starts once with
  no resume point (nothing else is lost). A second key for the anchor
  would have kept v0.5.0's millisecond, but two writes per pause aren't
  atomic.
- Keys are at most 15 characters (NVS's limit).
- **What a tap changes is written once the taps rest** (0.12.0:
  `app/NvsLater`; when, `lib/core/SaveLater`, host-tested in
  test_save_later). The screen's off-after, brightness and Touch when
  off, the idle
  power-off, the Bluetooth power, the repeat mode, Auto DJ's keys, the
  search keys, the equalizer's setting and the Library's view are
  queued (the value applies at once) and written 1.5 s after the last
  change, 6 s after the first at most, each namespace opened once, with
  one `[nvs] saved ...` line; a key queued again is written once, with its
  last value. A write held the loop a few ms in the middle of the tap that
  made it (longer when NVS's page fills and a sector is erased), and the
  other core's tasks that run from flash stand still while it lasts.
  Before a restart or a power-off what is queued is written at once, ahead
  of the play log's card writes (`lib/core/OrderlyEnd`).
  Before a restart or a power-off (`PowerSettings::restart()`,
  `IdlePower::powerOff()`) what is queued is written first. The language,
  the tips' flag, the CPU speed (its restart follows), the queue's
  position and resume point and the Bluetooth stack's keys are written as
  before.

The keys of schema 8, by namespace: `meta` (schema); `input` (cal,
cal_ask, haptics, railtick); `player` (bt_name, bt_forgot, bt_fresh);
ESP32-A2DP's `connected_bda` (last_bda: the remembered headphones); `power` (cpu_mhz,
bt_tx, boot_cpu, idle_after, off_idle); `screen` (off_after, bright, and
schema 6's touch_off); `ui`
(coach, schema 3's lang, schema 7's search_keys and schema 8's lib_view);
`queue` (gen, pos,
resume, and schema 2's
repeat); `autodj` (schema 4's on, mode, floor, match, and schema 5's
moods); `plays` (schema 6's epoch, seq, boots); `clock` (schema 6's
phase, an i32, and set, a u8); `eq` (schema 7's setting). Schema 7's are
the same without `lib_view`, schema 6's without `search_keys` and `eq`
too, schema 5's without `touch_off`,
`plays` and
`clock` too (a unit that ran PR #27's builds has the last two all the same,
but for `clock`/`set`),
schema 4's without `moods` too, schema 3's without
`autodj`, schema 2's without `ui`/`lang` too, schema 1's without
`queue`/`repeat` too. The Bluetooth stack keeps its bonds in
its own namespace, which the firmware never touches.

### Moving an existing unit to the new layout

A unit flashed before this layout has NVS at 0x9000 and LittleFS from
0x410000 to 0xFF0000. A plain `pio run -t upload` writes the new table and
app but leaves the old NVS at 0x9000 (now unused) and old LittleFS bytes
where the new NVS sits. So either carry the settings over or start clean.

**Carry them over** (the pairing, the calibration, the settings). Raw NVS
pages carry no addresses, so they work anywhere in an NVS partition: copy
the old 20 KB (5 pages) to 0xC10000, padded to 64 KB with erased pages.
Do it before the new firmware first boots, from PowerShell, with the
Core2 on COM3:

```powershell
Remove-Item Env:MSYSTEM -ErrorAction SilentlyContinue
$esptool = "$env:USERPROFILE\.platformio\penv\Scripts\esptool.exe"
# 1. The old NVS, before anything is written. no-reset (here and in 3)
#    keeps the old firmware from running (and writing NVS or its LittleFS)
#    between the steps.
& $esptool --port COM3 --after no-reset read-flash 0x9000 0x5000 nvs-old.bin
# 2. Padded to the new 64 KB with erased (0xFF) pages.
python -c "d = open('nvs-old.bin', 'rb').read(); open('nvs-new.bin', 'wb').write(d + b'\xff' * (0x10000 - len(d)))"
# 3. Where the new NVS is (write-flash erases the region first).
& $esptool --port COM3 --after no-reset write-flash 0xC10000 nvs-new.bin
# 4. The new bootloader, table, otadata and app.
pio run -e core2 -t upload
```

The old copy at 0x9000 stays, unused, until a single-file install writes
its 0xFF padding over it. The flash's LittleFS starts empty: the firmware
formats it at the first mount, which happens only when there is no SD card
(with a card in, LittleFS is never mounted and the old bytes just sit
there). `pio run -e core2 -t uploadfs` for the test audio; the SD card isn't
touched. The boot log's `[flash] running ota_0 ...` line and `L` confirm
the layout, and the Output tab should show the headphones still paired.

The order can also be upload first, then steps 1-3 (read the old NVS
before the upload, `esptool erase-region 0xC10000 0x10000`, write it, then
reset): the new firmware boots once in between on whatever sits at
0xC10000, and the erase and rewrite undo anything it saved there.

**Done on the developer's Core2 (2026-09-30)**, upload first as just
described, after a full 16 MB `read-flash` backup (checked with
`verify-flash`, the chip's own MD5). The NVS read back from 0xC10000 was
the old 20 KB byte for byte, then 44 KB of 0xFF; the new firmware loaded
it with no `[nvs]` line (110 of 2016 entries used, 11 namespaces). Every
key (dumped offline from the raw pages: the input calibration, `cal_ask`,
the Bluedroid `bt_config.conf` bond blob, `connected_bda` (the headphones' address),
`bt_name`, the Bluetooth power, the screen settings, the queue position,
the PHY calibration) matched the old image. On the console, `as` (the
whole touch table), `B`, `q`, `T`, `I`, `Ps` and the boot's settings lines
were identical to before, and the stack paged (the headphones' address) by itself.
The headphones were asleep, so no link proved the bond keys work; they are
the same bytes. LittleFS wasn't mounted (a card was in); a host-side mount
of the old bytes now under `spiffs` (littlefs-python) fails with
LFS_ERR_CORRUPT, which is what makes `LittleFS.begin(true)` format.

**The single-file install keeps the settings (measured the same day).** The
merged `firmware.factory.bin` (2,288,048 bytes, so it writes 0x0 to
0x22E9B0; esptool erases 0x0-0x22EFFF) was written with `esptool
write-flash 0x0 firmware.factory.bin`, no erase. The 64 KB at 0xC10000
read back byte-identical before and after, and after the reboot `as`, `B`,
`q`, the settings and `L` matched the lines from before the migration.

**Or start clean:** `esptool --port COM3 erase-flash`, then `upload` (and
`uploadfs`): the unit starts as new (the language picker, the touch check,
pairing, the coach cards).

## Versions

Versions are SemVer git tags, `vMAJOR.MINOR.PATCH` (v0.5.0 is the first;
up to v0.15.0 the releases were called betas, since v0.16.0 they are named
by their version alone); the README has how to cut one.

- **From git, at every build.** `tools/version.py`, a pre-script, runs
  `git describe --tags --match "v[0-9]*" --always --dirty`: `v0.5.0` on
  the tag, `v0.5.0-3-gabc1234-dirty` past it (`-dirty`: tracked files
  changed). With no `v*` tag reachable, `--always` gives only a hash, and
  the build reads `v<NEXT_RELEASE>-dev+abc1234[-dirty]`; `NEXT_RELEASE`, at
  the top of the script, is the only place a version is written by hand.
  Without git at all: `v0.17.0-dev+nogit`.
- **One file recompiles.** The script writes
  `$BUILD_DIR/generated/PlayerVersion.h` (`PLAYER_VERSION`, the commit,
  its date and time in UTC), rewritten only when its text changes, and
  puts that directory on the include path of `src/` only (a build
  middleware: the libraries' command lines don't change). Only
  `src/app/Version.cpp` includes it; the rest asks `app/Version.h`. A
  global `-D` would have changed every command line at every commit and
  rebuilt the framework and libraries each time.
- **The commit's date, not the build's.** About used to show `__DATE__`;
  now everything ours that names the build (the version, the date, the
  app description's time and date) comes from the commit, so building the
  same commit again doesn't change them. (Whether the whole image is
  byte-for-byte reproducible hasn't been checked: that's the framework's
  and libraries' business too.)
- **The image's app description.** `esp_app_desc` (256 bytes, first in
  the flash rodata: what the bootloader, `esptool image-info` and
  `esp_ota_get_partition_description()` read) carried the prebuilt Arduino
  libs' version ("6671d0b", project "arduino-lib-builder"): pioarduino's
  Arduino builder has no `PROJECT_VER`. IDF defines it weak, so
  `Version.cpp` defines its own with our version (cut to the field's 31
  characters; a release tag must fit), project "mstream-mp3-player", the
  commit's time and date, and every other field as IDF's
  `esp_app_desc.c` fills it for this sdkconfig (`IDF_VER`, the eFuse block
  revisions 0-99, the 64 KB MMU page). The linker map shows it at
  0x3f400020 and IDF's in the discarded sections. esptool still writes the
  ELF's SHA-256 into it (pioarduino's `--elf-sha256-offset 0xb0`), and
  `esp_app_get_elf_sha256()` reads it from there. A WiFi update will
  compare this version.
- **Checked after every build.** The script also reads `firmware.bin`'s
  app description and fails the build (and an upload) unless it holds
  the magic word, this build's version and `firmware.elf`'s SHA-256: if a
  framework update ever stopped the override from winning, the build
  would say so. A build ends with `version: the image says
  v0.5.0-dev+ac93229-dirty, ELF a12e6cfd`.
- **Where it shows.** About's Version row: the version (Body, Small when a
  long dev version doesn't fit) under "Version (2026-09-30, ELF
  1a2b3c4d)": the commit's date and the first 8 hex digits of the ELF's
  SHA-256 (`about.version_label`, measured by test_ui_library with
  every hex digit and the longest versions). The boot screen, under the
  mStream logo (Body, or Small for a long dev version; measured by
  test_ui_library). Output > About > Device info's Firmware and Build
  rows (the version; the commit, its date and the ELF digits). The first
  serial line,
  `mstream-mp3-player v0.5.0 (commit abc1234, 2026-10-01), ELF 1a2b3c4d`.
  The console's `L`, the running image's app description. The ELF digits
  match a crash report to the `firmware.elf` that decodes its backtrace.
- **`RELEASE=1`** (set by CI when it builds a tag) fails the build, before
  anything compiles, unless: HEAD is exactly a `v*` tag
  (`git describe --exact-match`) that is SemVer and fits the app
  description; `git status --porcelain` is empty, untracked files
  included (they would be built but aren't in the tag); no `-DBT_SINK_NAME`
  with a name, in the environment's build flags (`local.ini`'s `[local]`
  arrives through them) or `PLATFORMIO_BUILD_FLAGS`; and no `local*.ini`
  sets a `*flags` option. It warns when the tag isn't `v<NEXT_RELEASE>`.
  Tried on a throwaway clone tagged v0.5.0: the release build passed and
  read v0.5.0; a changed README plus an untracked file, a `local.ini` with
  a name, the name in `PLATFORMIO_BUILD_FLAGS`, a tag `v0.5`, and a commit
  past the tag each failed it with their reason.
- **`RELEASE_TAG`** (CI sets it with `RELEASE=1`, to the tag that started
  the run) names the tag instead of `git describe`, which prefers an
  annotated tag over a lightweight one on the same commit (and breaks ties
  by name, so `rc.10` over `rc.2`): promoting `v0.5.0-rc.1` to `v0.5.0`
  would otherwise build an image labelled rc.1. It must point at HEAD.
- **CI** checks out with the tags (`fetch-depth: 0`), or every build
  would read as `-dev+hash`. The header also has `PLAYER_TAG`: the tag
  when the build is exactly one with no tracked file changed, else "",
  and `PLAYER_RELEASE`: 1 only when `RELEASE=1` was set and every check
  above passed. `tools/package_release.py` names the source and the
  release after the tag (a `v0.5.0-3-gabc1234` describe is valid SemVer
  too, so the version alone can't say), and `--release` takes only a
  `PLAYER_RELEASE` build: a plain build of a clean tag checkout can still
  carry a gitignored `local.ini`'s headphone name.

## Library and queue

Everything the player knows about the music is one `LibraryIndex` in PSRAM,
the single store: a string arena, fixed-size records and sorted views
(~80-90 B a track since `library.idx` v6, 2 B more with v7's mood words
on a card whose transfer gives them; nothing in internal RAM). The queue,
the player and later the browsing UI hold its **track ids**, never
strings.

- **Track ids** (`TrackCatalog`): `0 .. n-1` are the index's tracks, and
  `0x80000000 + k` the built-in tracks (the test tones and the click tracks,
  paths `tone:...`), which are there with or without a card. The catalog turns
  an id into a path to play or a title and artist to show, into the caller's
  buffer, when needed. An id it doesn't know (a library rebuilt under it) gives
  the path "", which the backend fails and the player skips.
- **Boot** (`app/Library`, docs/METADATA.md 3.2.2 and 3.8): on the card the
  boot doesn't walk to decide. It reads the transfer's root and its tags
  file's header (`cardroot::read()`), opens the device's records
  (`TagStore::open()`, its recovery first) and reads `library.idx`'s header
  (`LibraryIndex::peek()`); `libraryboot::decide()` loads the index when it
  was built for this card's transfer identity (blocks of exactly the saved
  size, no sorting, no build peak, checked by a checksum), builds it from
  the records otherwise (`LibraryBuilder` over the transfer's tags file and
  the device's `tags.bin`, the journals compacted first), and walks
  `/music` into a path-named index only on a card with no records at all (a
  card-reader card, or this firmware's first boot). A root the card fails to
  read at each of four tries (`cardroot::readAtBoot()`: 1.4 s of waits, about 10 s
  more against a card that has stopped answering, ESTIMATED) isn't taken for no
  transfer: a library built from a transfer is loaded as it is, and no card jobs run
  that session; any other boots as on a card with no transfer data.
  A build is saved aside
  and renamed in (METADATA.md 2.12.6's rule), with what it was built from;
  a build deferred for memory (`/.player/build.req`) runs at the next boot;
  a `library.tmp` a cut left whole is taken. All of it is lib/core
  `LibraryUpdate::boot()` (METADATA.md 3.9), host-tested with a power cut
  at every step.
  On the flash fallback `/music` is walked for its paths at every boot and
  hashed into a signature, and `library.idx` loaded when it was saved for
  it, as before. The card is checked in the background (below).
- **Folders and covers**: every file under `/music` that isn't audio is
  counted in its folder (the Folders view lists only folders and audio
  files, and says "14 audio files, 1 other"), and a folder's cover image is
  picked from them by name: `cover.jpg`, then `folder.jpg`, then
  `front.jpg`, then any other `.jpg`/`.jpeg` (`imageRank()`; the largest of
  several such is picked when the cover is made). An album's cover is its
  folder's, else its first track's folder's (a disc subfolder). A folder
  with no audio anywhere under it (artwork alone) is left out of the folder
  views. A folder's whole tree is one run of the tracks-by-folder view
  (`treeTracks()`: its own files A-Z, then each subfolder's tree), which is
  what a folder's Play plays. (The cache file's version went to 2 with the
  36-byte folder record: an old cache is rebuilt once.)
- **Names** (no tags are read yet). The artist is the depth-1 folder, the
  album the depth-2 one. A track's disc, number and title come from its
  file name, read with the other names in its folder when the build
  finishes (`trackname::Folder`, host-tested in test_track_name; the
  index's `readNames()` gives it each folder's files, one run of the
  tracks-by-folder view). The title stays a slice of the file name, so the
  24-byte track record only gained `disc` (its spare byte). The shapes, and
  how many of a real library's 19,371 MP3 and FLAC names each one changed
  (measured over the names only, by a mirror of the first cut of these
  rules; the review's fixes, marked "since", were not measured again, and
  they make the artist-number rule read fewer names):
  - `06 - Title`, `06. Title`, `06_Title`: up to three digits (at most 255) and
    a separator, as before; now also `(06) Title` and `[06] Title` (72
    names). Four digits are no number (`1999 - Title`).
  - `1-01 Title`, `2-03 - Title`, `2.04 - Title`, `1-5. Title`: disc and
    number (229 names in 16 folders; before, every disc-1 track read as
    number 1, titled "01 Title"). Only when every name in the folder that
    starts with a digit has this shape, two at least, so a lone `1-02
    Title`, `09-10 Live` among `01 Intro`s, `1-800 Hotline` and the
    scene-style `01-404-name` read as before (`1-800 Hotline` as track 1,
    "800 Hotline", by the plain rule). `2-04 04-Title` drops the number
    written again (20 names, all joined by `-`); since, only when `-`, `_`
    or `.` joins it and at least half the folder's disc-track names repeat
    theirs, so `1-10 10 Paper Kites` keeps its title.
  - `101 Title`, `204-title`: disc and number from three digits (143 names
    in 7 folders), the same folder rule, and each disc's numbers start at 0
    or 1 (`365 Steps` beside `500 Stairs` is no box set). 301 and up had no
    number before, so a third disc played first.
  - `Artist - 03 - Title`, `Artist - Album - 03 Title`, `CD2 - 03 - Title`
    (1,260 names in the first cut): the first ` - ` followed by 1-3 digits
    and a separator, not a number that runs on (`Artist - 1-800 Lanterns`,
    `- 24-7`, `- 1.5 Hours`). A disc comes from the end of the part before
    it: the whole part (`CD2`, `Disc 2`, `Disk 2`: 15 names whose numbers
    restart), its last ` - ` part (`Album - CD2`) or a bracketed one
    (`Album (Disc 2)`, `Album [CD 2]`). Read when the part before it
    - starts with the folder's artist (`textfold::startsWithName()` at one
      of its ` - `s, so `Artist feat. Guest - Album - 02 Title` and an
      artist `A - B` count; a name that starts with a digit only so:
      `10 Lanterns - 01 - Title`, whose digits then never read as a
      number) and the rest of it, past the artist and a disc, is the same
      in every such name of the folder; or
    - is a disc part alone, or is the same, past a disc, in every name of
      the folder;
    and the numbers are a track list's: ` - ` follows the number, or the
    folder has two such names, at least half of it, with no number twice
    on a disc (two names alike but for the extension are a copy, not a
    repeat) and the lowest 0 or 1 or one written `0N`. Since: the "same
    rest" part (two albums, EPs or works numbered from 1 in one folder,
    `Artist - Suite No. 1 - 1. Overture` / `No. 2 - 1. Overture`,
    interleaved before it; now they keep their file names' order, as
    before this rule), the track-list test (a single's `Artist - 7 Kites`
    beside `7 Kites (Instrumental)` lost its 7), ` - ` rather than any `-`
    after the number, and the digit-led artists. `Artist - 99 Lanterns`
    among `Artist - Title` names keeps its title.
  - The artist off the title: `03 - Artist - Title` shows "Title" when the
    part before a ` - ` is the folder's artist as `textfold::sameName()`
    compares them (Full folding and lower case, letters and digits only,
    so the `/ : ? " * < > |` a FAT name can't hold don't count, and one
    leading "The"; a letter of another script by its Unicode lowercase,
    since [I18N.md](I18N.md)'s phase 0, which also lets a folder in
    another script take its tags' spelling and ARTISTSORT), something follows, and no shorter part before a ` - `
    is (2,667 names: 2,615 after a plain number, the rest after the other
    rules; since, past later ` - `s too, for an artist named `A - B`).
    `Title - Live` and a compilation's `Other Artist - Title` stay whole:
    the index has no track artist to put "Other Artist" in (161 such names
    sit in "Various Artists"-like folders, 213 more start with the artist
    and a guest), so that waits for the tags.
  - In all, 4,319 names (22 %) read differently: 4,186 titles, 1,677
    numbers, 387 now have a disc; 6 folders play in another order. Of the
    24 folders where a number came twice, 12 are fixed; 6 hold two copies
    of the same tracks, and 6 hold two discs numbered from 01 with nothing
    in the names to tell them apart, which only the tags' disc numbers
    can order. Disc subfolders (`CD1`, `CD2`: 30 albums, none past `CD9`)
    already played folder by folder.
  - **Sort names** (`textfold::sortName()`): the Artists and Albums lists,
    an artist's albums, their A-Z rail buckets and jump grid
    (`LibraryTabPage::railName()`) and an artist row's initial go by the name
    past one leading article: mStream's list (its `orderName`), the, el,
    la, los, las, le, les, not "A"/"An". "The Lantern Choir" is under L, its
    name shown whole; names that sort alike go by their whole names
    (`compareSorted()`). On that library: 59 of 705 artist folders, 126 of
    1,730 album folders. The Folders view, `findTrack()` and the tree keep
    the names as they are.
  - The cache's version went to 4 for these on their branch, and to 5
    when they merged with feature/opus, whose version 3 lists `.opus`
    tracks: the two had the same record sizes and path signature, so a
    card that ran one build would have loaded the other's cache as its
    own (the old names, or no `.opus` tracks, and a rail out of step with
    the order), and each refused the other's version. Now a cache of
    version 2, 3 or 4 loads as `Outdated` and is rebuilt once. The rules
    read an `.opus` name as an `.mp3`'s or a `.flac`'s: `readNames()`
    runs over every track the extension list accepted, and
    test_library_index has each shape in the three formats, mixed in one
    folder.
- **`library.idx` v7** (docs/METADATA.md 3.4.3, built in its N2; the mood
  words docs/MOOD-FILTERS.md 5.4): 32-byte tracks (a title of their own
  when a tag's isn't inside the file name, the record's artist, a 16-bit
  number, the length, where the names came from), 28-byte albums (the
  elected artist line, year, discs, `kLoose`), each artist's and album's
  sort key with the views (the Library's rail, row letters and jump grid
  key on it, as the A-Z order does), the strings in 64 KB chunks, the mood
  words (a u16 per track id, last before the sum; no block at all when no
  track has one), and a header with what the index was built from (the
  transfer's identity, D's checksum, and today's walk signature) and the
  words' two counts (0 or the track count, and the tracks with a word: 24
  count words, 22 in v6). A cache of versions 1-6 is `Outdated` and
  rebuilt once: the first start of a v7 firmware rebuilt the 19,413-track
  test card from D in 11,193 ms (MEASURED 2026-11-06), the queue kept;
  0.12.0 reads v7 as Corrupt and rebuilds too. The firmware builds it from
  the tag records (`LibraryBuilder`: the transfer's and the device's,
  merged per file, Stage A's names; METADATA.md 3.4, 3.8), or from the
  walk on a card with none. A track's word comes only from the record the
  build takes when that is T's (`kFromTransfer`) with a mood tail a reader
  accepts (METADATA.md 2.6.4, MPTG minor 1); a D record's is never taken,
  and `Result::withMoods` counts the words taken. The build stamp leaves
  the words out: a word doesn't change what a track id means. On that card
  with 17,954 words the block is 38,826 B and the index 1,748,476 B (90.1
  B a track), the same card's T records without tails 1,709,650 B plus the
  block (MEASURED 2026-11-06). The words' rules are `lib/core/MoodFilter`
  (MOOD-FILTERS.md 4.1, 5.3, 5.4: a tail's check and its word, a filter's
  11 bits, the song and album rules), host-tested in test_mood_filter over
  `test/fixtures/card/moods.json`, the same rules as
  `tools/moodfilter.py`; no IRAM, no allocation.
- **The card worker's jobs** (`app/CardTasks` on the loop, `app/CardWorker`
  the task, lib/core `CardJobs`; METADATA.md 3.2.3, 3.3, 3.8): 2 s after
  the UI's first frame the **validation walk** lists `/music` a folder a
  step, skips the folders whose digest D knows, and records what changed
  in `walk.jnl` (an unchanged card writes nothing); the **tag scan** reads
  the files no fresh record covers (the playing track first, then the
  queue's next ones, the Library tab's page, then the rest), a file a step,
  into `tags.jnl`; **compactions** fold the journals into `tags.bin`. Each
  hand-off is `ScanScheduler`'s, which holds the walk and the scan while a
  list moves or the Library's search works (on a lit screen, its page
  drawn: in the dark or under a modal none is seen moving, whatever its
  page owes), input just came (a list moving counts as input, so a fling's
  end is followed by the same 500 ms of quiet as a touch),
  the ring is low, a track changes, a seek or a Bluetooth setup is under
  way, after an underrun or a long decode pass, and the scan below 10%
  battery off USB. Bluetooth holds them, and the update step's save, for a
  page burst or a pairing and the 3 s after a link event, and since
  2026-11-19 a link until its AVRCP is up (at most 10 s from the link),
  then 3 s: Bluedroid opens AVRCP itself 3.5 s after A2DP opens, an SDP
  search that dips internal RAM about 5.5 KB for a moment (MEASURED), and
  with the link's 3 s alone a walk the burst held started 0.73-0.80 s
  before it in every recorded linked boot (MEASURED). With an MP3 playing
  in silent mode before the link that took internal RAM to 35,916 B
  (MEASURED, main 89188f4), under G5's session floor. A link that comes
  mid-walk cuts the slice, and the worker's 3 s idle exit then ends its
  task (its 7.5 KB stack) at about the link + 3.0-3.3 s, just before
  AVRCP's set-up; while the link waits for AVRCP the idle task ends at
  once (`CardWorker::release()`), which widens that margin to the whole
  wait. A compaction, the update step's save or its build already running
  at the link isn't cut (only a slice is) and still meets it; covers,
  waveforms' reads and the build aren't held by Bluetooth at all. The work
  starts about 3.8 s later after a link on Powerbeats Pro (about 7 s later
  where their AVRCP came at about 7 s, once a stream had started before
  it: a listener's PlayGate start), at the link + 13 s with headphones
  that never open AVRCP, and an AVRCP that comes after the 10 s still
  holds it 3 s after it (METADATA.md 3.3.9, "The wait for AVRCP"). On the
  device (2026-11-19, rd-g5-fix2, that sequence) the low rose to 45,124 B
  (MEASURED). Before the link, the headphones' radio link being set up
  holds them too (at most 8 s from its rise, and from each page of ours
  over it, then 3 s; the worker's task ends at once then as well): the
  same day a radio link the headphones opened after the burst had backed
  off met the walk the back-off's 3 s released about 0.15 s later, SDP,
  A2DP and AVRCP together, and internal RAM went to 42,544 B (MEASURED,
  rd-g5-fix1), 464 B under G5's floor (METADATA.md 3.3.9, "The radio
  link's set-up"). A
  hand-off of the walk or of the scan's rest is a slice of steps (18 ms
  lit; 60 ms dark, the walk's 250 ms), cut after its step the moment one
  of those holds; the walk's slices run level with the loop, the scan's,
  compactions and the save only while the screen is dark (METADATA.md
  3.3.9: one step a hand-off made the loop's sleep each step's floor, 2.7
  min for a 20k walk). A walk that fails runs again a minute later, twice
  at most, and while the card's records don't list it (the first boot's
  walk failed) no update step runs: built from what the scan had read, it
  would keep only those tracks.
  The **update step**
  (lib/core `LibraryUpdate`, METADATA.md 3.4.2 and 3.9: the index built
  again from the records, the queue carried through `queue.txt`) follows
  the scan's end when the journal took records since the last one, or a
  walk that found 200 new files or more (they show with their file names
  at once). Once asked it holds the scan; after the journals' compaction,
  with the worker free and a safe point (nothing plays, or the heard track
  has the pause's length left and 5 s: the last step's measured fence, or
  1 ms a track before one, at least 20 s and at most 30 s; and no seek in
  2 s; none while a restart is asked, whose pause would make one), the
  worker's task there (made first: the build must start
  at once), and memory for it (else `/.player/build.req`, and the next
  boot builds), the loop puts up a **fence**: the queue flushed and its
  memory lent to the build (the player fenced: pause and resume still
  act, nothing reads the queue), the index hidden from every reader
  (`Library::index()` nullptr, the catalog without one; Now Playing keeps
  its track's names from a held copy, the lists say "Updating the
  library…", skips, seeks and queue edits wait), Thumbs' pools lent. The build is a
  card-worker step at the loop's priority, the loop live meanwhile; then
  the fence comes down (the queue read back with the new ids; a track
  that ended inside it starts nothing: the next waits, paused), and the
  save is another worker step, the scan and compactions waiting for its
  end. On a card that doesn't answer (pulled while on) it fails before the
  fence, and on one whose reads fail as the build reads it, at its end
  (nothing walked or saved: the last `library.idx` loaded again at once, or,
  a pulled card, at the next boot);
  a power cut at any step leaves a card the next boot reads whole.
  A file the scan reads
  stops being Pending in the index (a card walked into a path-named index
  has every file Pending), and the playing track's tags show on Now
  Playing at once (`TrackCatalog::Overlay`). A full or pulled card isn't
  tried pass after pass: a failed compaction waits for the next ask, a
  refused chunk 30 s. The Library's
  status line and toasts say what it does ("Checking the card…",
  "Reading tags 1,234 / 19,410", "Found 12 new tracks", "Library
  updated").
- **The names shown** (docs/METADATA.md 3.7, built in its N9):
  `TrackCatalog` names a track by the index (its tag's title, its own
  artist display else its album's line, the album's elected name and
  year, the record's length as the backend's hint), and
  `lib/core/LibraryText` makes the Library's row and header texts from it
  ("2001 · 14 tracks", "Artist · 2001 · 14 tracks", a guest artist under
  its track, "Disc 2" dividers, the rail's sort names). An album with no
  record shows its artist's name as its line, so a path-only index reads
  as before; an album whose records give no album value, or only blank
  ones (White_Space alone), keeps its folder's name, and a blank title is
  the file name's (`library.idx` rules 2). An artist folder's own tracks
  are an album named "" in the index, and every place that names one,
  the console's `ql` and `[queue] playing …` lines included, says "(loose
  tracks)" (`librarytext::albumShown()`; "(no artist folder)" for the
  files right under `/music`, `g`'s `[index] artists A-Z:` line too). The
  A-Z lists, the rail and the jump grid sort a name past any White_Space
  it starts with (an album tagged " Zebra Songs" is a Z). One track can have fresher names than the index
  (`TrackCatalog::Overlay`: the scan reads the playing track at once), for
  that index's build only, set by the scan (above). The console's `gs`,
  `gt</music/...>`, `gr`, `gw`, `gb` and `gv` (`app/TagConsole`,
  `lib/core/TagText`) report the scan and the card worker, dump one file's
  tags and records (T's mood tail as its bytes stand, valid or not, what a
  reader takes, and the index's word), and ask the worker for a Rescan, a
  walk, a build or a check of the transfer's files (`gb!` the update step
  deferred to the next boot, `gs0` the worker's figures from now: the
  device batch's L4 and L3); `gc` and `gl` are the sector cache's switches
  and L0's bench; `gw?` is the waveform index's state, `gw=<99 digits>`
  and `gw#<480 hex>` a test shape with no card, `gw-` drops it
  (`app/Waves`; `gw` alone is the walk). `gm` is the index's mood words
  (the tracks with one, the coverage, the block's bytes; `g` prints the
  block on its PSRAM line and the tracks built with a word on the
  builder's), and `gm<hex>` the tracks and the albums a filter's 11 bits
  let through (bare hex, 1-4 digits; a value that isn't a filter is
  refused), each pass's time and the first 8 of each, counted as
  `tools/synthtransfer.py --check --mood-filter` counts them off the card
  (`Library::moodReport()`; the counts are `lib/core/TagText`'s,
  host-tested). Behind the update step's fence it says so and counts
  nothing. On the 19,413-track card with 17,954 words, idle, the tracks
  pass took 5-12 ms and the albums pass, over 1,707 albums, 14-31 ms
  (MEASURED 2026-11-06; MOOD-FILTERS.md 9.6).
  `gs` checks `tags.bin` and the transfer's tags file a piece a loop pass
  (`lib/core/TagCheck`, about 10 ms a pass, none while a list moves on a
  lit screen), once the card worker's step under way is taken in, with no
  new compaction meanwhile (`CardTasks::holdForConsole()`), `tags.bin`
  not read while one is under way (`tagcheck::Turn` waits for it, and
  says so: a compaction puts a new `tags.bin` in place at its end, and a
  read across that once called a whole D absent), and either file read
  again if the card was mounted again under it (its handle gone); 32 s
  with the screen lit and 60 s dark on a 19,412-track card, paused,
  52-75 s while tracks play (MEASURED 2026-10-14). Its phases are
  `tagcheck::Gs`, host-tested; `TagConsole` does its reads and prints its
  lines (`tagcheck::GsIo`). `gt` and `gl` read in one go (`gt` not while
  a compaction is under way).
  The Output tab's **Library row** (METADATA.md 3.3.6) counts the tracks
  and where their names come from ("18,000 from the transfer, 1,400 read
  here, 10 without tags"), with a Rescan tags button that asks first.
- **The queue** (`QueueModel`, host-tested): track ids in a PSRAM array (12 B an
  entry with its key and its rank), a current position, and one level of undo. Its edits
  are the design's Library and Queue actions: Play (replace the queue, start at
  a track), Play next (after the current entry), + Queue (append), remove a
  selection, move a selection after the current entry, Clear up next (keeps
  what plays and what played), Clear. Each entry has a **key** given when it
  joins and never reused, so the UI can keep a selection or a row across edits;
  its top bit marks the entry **heard** once it has been the current one
  (what a full queue's add may push out: [QUEUE-MODES.md](QUEUE-MODES.md) 15.8).
  Each edit saves a snapshot first; undo puts the queue back, keeping what
  plays current if it was in the queue then. **Shuffle** ([QUEUE-MODES.md](QUEUE-MODES.md)
  section 2) reorders the entries themselves, so a position is a play
  position everywhere (the Queue tab shows the order that plays, the saver
  writes it, `step()` and `peek()` walk it): on, what is up next is
  shuffled (Fisher-Yates, `lib/core/Shuffle.h`, seeded from `esp_random()`)
  and the current entry and what played stay put; each entry's **rank** is
  its place in the queue's own order, and off sorts back by rank, the
  current entry in its own place. A toggle is no edit: it drops the undo
  and allocates nothing. A snapshot carries the mode it was taken in and
  undo puts it back: Shuffle all's Play turns shuffle on as part of the
  edit (`replace(.., shuffled)`), so its Undo puts back the old queue and
  the mode it had. While shuffled, Play puts the chosen track first
  (a container's Play, `kAnyStart`, a random one) and shuffles the rest
  after it, the ranks the given order; Play next ranks right after the
  current entry and + Queue after the highest rank, never shuffled in (the
  listener put them there); a move to play next ranks the moved right after
  the current entry; an add to an empty queue is laid out as a Play from
  its first. The three adds (`replace()`, `insertNext()`, `append()`, and
  `PlaybackController`'s `playNow()`, `playNext()` and `addToQueue()`)
  take the tracks as a u32 array or as an **id view** (`lib/core/IdView`:
  u16 or u32 ids at a stride, read in place, made only by `IdView::of()`
  and `IdView::u16()`); the array forms are views of the array, and the
  queue copies the ids either way. So a stats shelf acts on its
  snapshot's u16 ids where they are, nothing copied or carved for the
  act (LISTENING-STATS.md 7.6; `test_queue` pins the two forms equal).
  **Auto DJ's add** ([AUTODJ.md](AUTODJ.md)) is `appendQuiet(track)`: one
  entry at the end, as an `append()` of one (ranked after the highest
  rank while shuffled, never shuffled in; the current entry on an empty
  queue), but no edit: it takes no snapshot, so the listener's last edit
  stays the one Undo undoes (its toast's Undo never takes Auto DJ's pick
  away instead). The new entry is added to that edit's snapshot as well,
  so the Undo of a + Queue, a Play next, a Remove, a move or a Clear up
  next puts back the listener's queue with Auto DJ's entry still last;
  not to a Play's or a Clear's snapshot, whose Undo brings back a queue
  that never held it. The undo is dropped instead when that snapshot
  holds 5,000 entries, can't grow or would rank past 0xFFFFFFFF, and
  when the queue is full: the oldest played entry is pushed out, as an
  add's is (QUEUE-MODES.md 15.8), and the undo goes with it (an Undo
  toast still up then goes: `Ui::queueUndoDropped()`, `UndoWatch`'s
  `Gone::Dropped`). Full with nothing played, it is refused.
  **`playEpoch()`** counts the new queues: every Play (Shuffle all's, and a Play of nothing), every Clear
  (of an empty queue too) and the Undo of either. Not `assign()` or
  `release()` (the boot's restore, a rebuild's read-back), the other
  edits, a toggle, a move of the current entry or `appendQuiet()`. Each
  one starts a new Auto DJ session, so no caller of Play or Clear has to
  say so.
- **Transport** (`PlaybackController`) plays the queue's current entry through
  the catalog and keeps its rules. **Repeat** (`setRepeat()`: Off, All or
  One; QUEUE-MODES.md section 3): a natural end follows the mode, a skip
  wraps unless the mode is Off. All goes from the last entry to the first,
  gaplessly; One plays the entry again at its natural end (gaplessly: the
  word is the entry itself, the self-join a queue of one on repeat always
  had, a new token each loop; `repeats()` counts them), and next, prev and
  a failure still move; Off stops on the last entry at its end (and next
  there stops too; prev at the first plays the first again). The firmware
  sets the saved mode at boot (Off unless changed: an updated unit stops at
  the end of its queue where it used to wrap); the engine's own default is
  All, as the host tests have it. `setShuffle()` toggles the queue's order
  as an action: the same entry stays current in the same state, the word
  on what follows moves to the new next. A track that can't be
  played is skipped, and once every track in the queue has failed in a row it
  stops (on the last entry with repeat Off, as the queue's end: a finished
  queue, below). **Auto DJ** ([AUTODJ.md](AUTODJ.md);
  [QUEUE-MODES.md](QUEUE-MODES.md) section 16): `addFromAutoDj(track,
  cue)` appends a pick inside an action (`appendQuiet()`), so the word on
  what follows reaches the backend at once and the pick joins gaplessly.
  At a finished queue (`endedAtEnd()`: stopped on its last entry at its
  end with repeat Off, nothing moved or started since; a natural end, a
  skip, a failure, the sleep timer's End of queue, or a track that ended
  inside the library update's fence with none after it) it cues the pick
  instead: the new entry current, paused at 0:00, marked
  `cuedByAutoDj()`, so nothing starts by itself after a silence and the
  headphones' Play doesn't start it (`pausedNotByListener()`, as after
  the sleep timer's pause); Play does. `naturalEnds()` counts the tracks
  that reached their end, so Auto DJ tells a skip from an end (its quick
  skip). **Prev restarts a track past its first 3 s** (`prevRule()`,
  host-tested in test_playback; every prev: Now Playing's, the console's
  `p`, the headphones'): more than 3 s in, the same entry from
  0:00 in the same state. Playing, it starts again (a start like any, faded
  in); paused, it stays paused at 0:00 (the backend lets the track go, Now
  Playing reads 0:00, no resume point is left to save), so nothing starts
  out loud from a paused prev; waiting for the headphones, it waits for
  the entry's 0:00. At 3 s or less the entry before, as ever (and it plays,
  as prev always did), and so while stopped, on a cued entry (at 0:00
  already) and on a track that failed. Until the backend has taken a start
  up (`IAudioBackend::positionKnown()`) the position is where that play
  asked to start: a quick second prev after a restart or a skip is at 0:00
  (the entry before), one right after a resume point's start at 2:30 at
  2:30 (a restart). A built-in track restarts like any. A restart is no
  skip and no edit: the queue, its undo and the sleep timer's "pause after
  this track" (and its count of boundary pauses) stay as they were. The
  log says `[player] prev: this track again from 0:00 (playing)` (or
  `waiting for the headphones`, or `nothing starts`); the headphones'
  `previous: this track from 0:00`. The edits that touch what plays go
  through it: Play starts the new queue; removing the current entry plays the next one that stayed (paused: it
  is cued; none left after it: stop); Clear stops; undo returns to the entry
  that was current if the one playing isn't in the restored queue. Play next,
  + Queue and Clear up next change nothing that plays, though they may
  change what comes next. **Gapless playback** ([GAPLESS.md](GAPLESS.md)):
  while the backend holds the current entry's track the player tells it
  what `advance()` would start next (`setNext()`: worked out again only
  when the queue, repeat, "pause after this track", the gapless switch or
  the sleep timer's gate change; the same track still next keeps its
  token, even when a library rebuild gives it a new key), and the backend
  joins it on at the file's end. When the backend reports that the join
  is heard (`takeAdvance()`, at the top of `update()` and of every
  action), the player does what `update()` would do at the track's natural
  end right then: the boundary's pause if "pause after this track" or the
  timer ends here; `advance()` if the joined track isn't what comes next
  any more (an edit that came too late to take it back out: Play next's
  track still plays next); otherwise the joined entry becomes current with
  no `play()`. A next pressed just after a join skips the track heard. `HeadsetKeys` works
  unchanged on top (`cueNext()`/`cuePrev()` move the current entry). A
  `Hold` (main.cpp's: Bluetooth is the output and the headphones aren't
  connected) turns every play into **Waiting**, a state of its own (not
  Playing): a new track is only selected (the backend drops what it had), a
  resume leaves the paused track where it is, skips stay waiting on the new
  track, play/pause cancels the wait (Paused); `release()` plays what waits,
  `cancelWait()` ends it paused (`PlayGate` decides which: see Bluetooth). For the sleep
  timer: `setPauseAfterTrack()` (at the track's natural end the next entry
  is cued and it stays paused at 0:00; at the queue's end with repeat Off,
  the natural stop; with Repeat One the same entry is cued at 0:00: the
  timer wins, and `SleepTimer::lastOfQueue()` makes that track the
  boundary for End of album and End of queue; `timerStops()` counts them) and `pauseByTimer()`
  (playing pauses, a wait ends paused); both mark the pause
  `pausedByTimer()` until any play.
- **Persistence** (`app/QueueStore` over `QueueSaver`, `QueueText`): the queue is saved as paths,
  one a line (`queue.txt`, header `mstream-queue 1 <entries> <current>
  <generation>`), so a rebuilt library, whose ids differ, finds its tracks
  again; paths that are gone are dropped (the card's word, not only the library's: one
  it doesn't list stays by its path, METADATA.md 3.2.2), and if the current one is among
  them the next one that stayed is current. A shuffled queue is **version 2**
  (`mstream-queue 2 ...`, each line `<rank> <path>`: QUEUE-MODES.md
  section 2.9), written only while shuffled, so the mode and the own order
  come back with the queue; not shuffled, the file is version 1 byte for
  byte. Older firmware reads a version 2 file as no queue file at all
  (`not a whole queue file, ignored`): a downgrade while shuffled loses the
  queue once. The repeat mode is NVS's (`queue`/`repeat`, queued on a
  change and written once the taps rest, `app/NvsLater`; read at boot
  before the queue). The file is rewritten 2 s after the
  last edit, 32 lines a loop pass (a 10,000-track queue is ~700 KB and never
  holds the loop), into `queue.tmp`, then renamed over `queue.txt`; an
  edit while a write is under way drops that write. Its passes wait for
  the loop's rule for its own card writes ("The loop's pass", above;
  `QueueSaver::Hold`): no pass of it while a list moves or a finger is on
  the glass, and none in the audio's moments until the file is 30 s
  behind. On a nearly full card
  `queue.tmp` takes the clusters the last save freed at once (the hole
  hint, METADATA.md 3.2.4). Before it, with one free cluster, two saves in
  a row read the whole FAT between them (on the host model, and on the
  device with main's firmware: 5.3 s on every second save, 2026-11-18),
  and a save right after a write that took and freed the only cluster
  took 5.6 s (the track after it underran). With the hint those saves
  read nothing from the card's FAT (135-146 ms). Its cost: the first time the
  text needs a second cluster (over 32 KB), on a card whose few free
  clusters are a run far from `queue.txt`, one save takes the freed
  cluster and walks the whole FAT to the run (host model,
  `test_hole_hint`: once in M9; 1-3 times in 124 saves of a growing
  queue on three such cards, where FatFs alone walked 3-11 times, M10).
  **Edits that never
  settle** (Auto DJ appending a 1-second track every second, at the cap
  each also pushing out the oldest entry: on the device's soak of
  2026-10-13 the file wasn't written for the last 59 minutes) get a
  **snapshot write**: once the queue has differed from the file for 30 s
  (`QueueSaver::kMaxStaleMs`), the next write starts without its 2 s and
  writes a snapshot of the queue as it is then (its tracks, and its ranks
  while shuffled: 4-8 B an entry, at most 40 KB, in PSRAM), which edits
  don't drop: it runs to its end, and the edits after it are the next
  write's. A full queue's write takes 3-6 s of passes, so the file is at
  most about 36 s behind. The file is the snapshot's whole queue, its
  header's current line the snapshot's; a position (and a resume point)
  is saved for it only while the queue is still the snapshot's, else NVS
  keeps the older generation's, which a boot never pairs with this file.
  A queue that fits one pass gets the plain write; with no memory for a
  snapshot, none is tried for 10 s and the plain write after 2 s of
  quiet goes on meanwhile. The snapshot and the plain writer share
  `QueueText`'s header and entry writers (`queuetext::writeHeader()`,
  `writeEntry()`), byte for byte. A snapshot write's bytes count in the
  update step's `alsoFreed` (`QueueStore::savingBytes()`: the fence's
  flush frees them); `q` says `(writing a snapshot)` and `N writes (S
  from a snapshot; last L ms)`. The
  position goes to NVS (at most once a second), tagged with the file's
  generation, so a track change doesn't rewrite the file and a position is
  never paired with an older file. The **resume point** goes to NVS too
  ("queue"/"resume", one blob: generation, line, the path's FNV-1a hash,
  ms, the length then, and its **anchor**: the bytes that start the track
  on the very sample it paused at, SEEK.md section 5): written at every
  pause (the player's `resumePoint()`: a paused track's position and the
  backend's anchor for it, `resumeAnchor()`, from the run index at the
  read position; or a start point that waits, with its own), and once
  more if only the anchor's sample moved (the pause's fade reads 64 frames
  more), so at every orderly shutdown (the CPU speed's restart pauses
  first; the idle power-off comes only paused or stopped; the sleep
  timer's end is a pause), and removed as soon as playback moves on (a
  play, a skip, another entry, an edit that changes the current entry).
  Nothing is written while playing (flash wear), so a power cut while
  playing finds none and the entry starts at 0:00. Like the position it
  pairs with the file of its generation: saved once the file holds the
  queue as it is, and again (at its new line) after an edit that only
  moved the entry. At boot one saved for the restored file's current line,
  whose track still has that path, becomes the player's **start point**
  (`setStartPoint()`, with its anchor): stopped, nothing plays, Now Playing
  shows that second and the length saved with it, and the next play
  starts there (the fade-in as always): by the anchor when it is still
  this file's, else by the second. It belongs to that entry's key: next, another entry, or an
  edit that changes the current entry drops it; prev on it (the Core2's or
  the headphones') goes to 0:00 of the same entry, whatever the second, and
  starts nothing: stopped stays stopped, as a paused track's restart does
  (a second prev is the entry before, and plays, as from stopped). `g0`
  carries it across the rebuild. It applies
  after any boot with one saved: the CPU speed's restart, the idle
  power-off, the power key while paused. Console: `q` and `l` print it
  (`[queue] resume point saved: 1:23.456 into 5 (generation 12): MP3 frame
  at 2345678 + 517 samples, preroll 2343590, exact; start point waiting:
  none`);
  `qs<sec>` sets a start point on the current entry (playing: it starts
  there now), with the length as known (the held track's; stopped or
  cued, the one told for the entry, as the bar shows it; else the
  catalog's) and no anchor (a seek: a second the run decoded is exact by
  its index), to check the seek without a restart; `qs0` clears it. A
  dropped start point stays dropped: an undo that brings its entry back
  doesn't bring the second back. `qS` toggles shuffle (`qS0` / `qS1` set
  it) and `qR` steps repeat Off, All, One (`qR0`-`qR2` set it), through the
  same helpers as Now Playing's menu (applied, saved, logged: `[player]
  shuffle on: 37 up next shuffled; 3 of 40 plays on`, `[player] shuffle
  off: the queue's own order again, now 12 of 40 (28 up next), in 23 ms`,
  `[player] repeat: one (this track again at its end; next and prev still
  move)`); an open menu follows them. `q` says both (`...; shuffle on,
  repeat all; undo: none; ...`), the boot `[queue] repeat: one (saved)`
  and `[queue] restored ... , shuffled`; each Repeat One loop logs
  `[queue] repeat one: 5 of 40 again (playing)` (the entry's key doesn't
  change, so no `now at` line), and `G` counts them.
  After a restart the queue is where it
  was, stopped. `g0` carries the queue across the rebuild the same way,
  through `queue.txt` (`QueueStore::remap()`, its sequence the portable
  `queueremap::run()`, host-tested in test_queue; docs/METADATA.md 3.4.2):
  flushed, the queue's entries and undo snapshot given to the rebuild
  (`QueueModel::release()`), read back after into blocks of exactly the
  file's line count. Nothing the size of the queue is held across the
  rebuild, so a 20,000-entry queue goes across with a peak of about
  0.32 MB after it (the old in-PSRAM text, about 1.5 MB in a doubling
  buffer, ran out at about 15,000). The track that plays keeps playing if
  it's still there, and a start point waiting (the resume point) stays
  with it. A card that can't take the file falls back to that text in
  PSRAM, sized exactly; past what PSRAM holds, the queue is cleared and
  `queue.txt` keeps the last one. A
  rebuild that leaves no library (out of PSRAM, or a card that went away)
  isn't taken as the queue changing: what survives stays in memory,
  playback stops if its track is gone, and `queue.txt` isn't rewritten.
  The file then holds more than the queue (as after a boot with no
  library, or a queue that couldn't come across), so the queue's moves
  aren't saved as the file's position, and the next rebuild (Try again,
  `g0`) reads the whole file back from its own line, as a boot would
  (`QueueSaver::keptFile()`); whether the track that plays is still the
  current one goes by its path.
  `assign()` gives the queue a block of exactly its size and no undo
  snapshot (the boot's restore, the whole-library default), and blocks
  grow by doubling. The queue holds at most 5,000 entries
  (`QueueModel::kMaxEntries`, docs/QUEUE-MODES.md section 15): a Play
  of more takes the first 5,000 (or the 5,000 from its start), shuffled
  a random 5,000; an add to a full queue first pushes out what already
  played (the entries before the current one that have been current,
  oldest first: a mark in each key's top bit; its section 15.8), takes
  what fits, and is refused only when the queue is full and no played
  entry can go; a longer `queue.txt` from an older firmware
  loads the 5,000 around its current line and is written again. So the
  figures above for 20,000 entries are what a queue no longer reaches: at
  most 60 KB, 120 KB with its snapshot, an 80 KB re-read.
  When and what to write is `QueueSaver`'s (lib/core, host-tested in
  test_queue: the timing, a failure keeping the last file); `QueueStore`
  gives it the card and NVS. `flushNow()` does it all synchronously, for
  the idle power-off: a write under way finished (or, if the queue changed
  since it began, dropped and written again whole), an edit not yet written
  written without its 2 s, then the position and the resume point. `queue.tmp` only replaces
  `queue.txt` complete, so a flush that fails leaves the last good file.
- **Playlists** (2026-12-08, the playlists design's step 2a; this
  player's playlists, made on it: `app/PlaylistStore` over lib/core's
  `PlaylistText`, `PlaylistFiles` and `PlaylistName`, host-tested in
  test_playlist_text, test_playlist_files and test_playlist_name; the
  view, the page and the name pad in the UI section's Library and
  Overlays; built and host-tested, not yet on a device. 2026-12-09, step
  2b: an add from anywhere, through the playlist picker, and its Undo;
  the picker and the hold sheets' split row in the UI section's Library
  and Overlays; built and host-tested, not yet on a device. 2026-12-09,
  step 2c, with the owner's decisions D1-D4 of that day: a page's edits
  (Remove, ▲ / ▼), a rename, a delete, and one Undo for the last change
  of any kind, the picker's New included: lib/core's `PlaylistEdit` (an
  edit's rules), `PlaylistRewrite` (the rewrite and the Undo's writes),
  `PlaylistUndo` (the record) and `PlaylistIo` (the write parts
  `PlaylistFiles` and `PlaylistRewrite` share), host-tested in
  test_playlist_edit and test_playlist_rewrite, the folder's new rules in
  test_playlist_files and test_tag_store; the store's side in
  `app/PlaylistStoreEdits.cpp`; edit mode, the More sheet, the rename pad
  and the delete dialog in the UI section's Library and Overlays; built
  and host-tested, not yet on a device).
  - **The folder** `/.player/playlists/` (METADATA.md 2.2, 2.11, 2.12.6),
    made at the first Save (`/.player` first, as the device's other
    files): one file a playlist, `<id>.txt`, its id 8 lowercase hex digits
    (a computer's upper-cased name reads the same), random 31-bit and not
    0, drawn up to 16 times against the listing and two card questions
    (`Fs::entry()`: its `<id>.txt`, and its `<id>.tmp`, which a listing
    may have kept and which may be a playlist's only copy; since step 2c
    a third, its `<id>.del`, a deleted playlist's file the Undo may still
    want or a listing hasn't purged yet; an id with
    any of them on the card is drawn again, a question the card failed ends
    the Save as the card failed; each question an `f_open` and its close,
    about 2-5 ms by the house's figure, ESTIMATED, not measured), kept for
    life: the page's `PageRef` id. Beside them: a cut write's `<id>.tmp`,
    a cut rename's twins (`<id>.xl1`-`.xl9`) and, since step 2c, a deleted
    playlist's `<id>.del` (below). The high bit
    is kept for mStream's copies (the playlists' step 3, "From
    mStream"). At most 200
    (`playlist::kMaxPlaylists`), each of up to 5,000 tracks
    (`playlist::kMaxTracks`, the queue's `kMaxEntries`: what a Play can
    queue).
  - **The text** (`playlist::parseHeader()`, `writeHeader()`; queue.txt's
    grammar with a magic and a name of its own): line 1 `mstream-playlist
    1 <tracks> <seconds> <untimed> <seq> <name>`, the four numbers
    unsigned decimal of 32 bits at most, one space after each, the name to
    the line's end (1 to 63 bytes, a typed one 24; a control character
    reads as a space; cut at a UTF-8 boundary, however long the line: a
    header past the 257-byte line buffer reads as its first 257 bytes, so
    a long name a computer wrote, past about 230 bytes, is cut to 63
    bytes at most and the playlist listed, read and checked as any
    other, not counted as not a playlist's), then exactly `tracks`
    lines, an absolute card path each as `TrackCatalog::path()` gives it
    (`\r\n` read too). `seconds` adds up the lengths known at the write
    (the DurationBook's, else the catalog's hint), `untimed` counts the
    others, `seq` is one more than the highest of the playlists the
    listing read (an add's: than that and the file's own), held at
    4,294,967,295 rather than wrapping to 0 (a computer may have written
    the top; seq 0 would sort the playlist among those never added to):
    the playlist picker's order, below. Since step 2c an edit, a rename
    and a delete keep it (none is an add: the picker's order stays; a
    Remove of every track, with no line the library doesn't list left,
    sends the playlist to its A-Z part, as an empty one: such a line
    stays counted in `tracks`). Another magic, version 2 or later, a field missing or
    signed, `tracks` over 5,000 or `untimed` over `tracks`, a name of
    spaces: not a playlist's, counted and not listed. The writer never
    writes a header the reader would refuse.
  - **A page's read** (`playlist::readDoc()`, `playlistfiles::load()`):
    one block, a 120 B `Doc` and 10 B a line of the header's count, and 4
    B more (`playlist::docBytes()`, laid out by `placeDoc()`, the edits'
    layout too: 624 B at 50 lines, 5,124 B at 500, 50,124 B at 5,000; in
    2a and 2b a 112 B `Doc` and 4 B a line, about 20 KB at 5,000): each
    shown row's id (4 B), and since step 2c the doc's **line map**, filled
    in the same one pass from the reader's `LineReader::consumed()`: where
    each line starts in the file (`Doc::at`, 4 B a line: `at[0]` the
    header line's bytes, its `\r\n` in, `at[lines]` the file's size,
    `Doc::fileBytes`; a line too long for the reader counted whole) and
    each shown row's line (`Doc::line`, 2 B: the lines it skips are the
    hidden ones), so an edit copies the file's own bytes by offset; the
    count checked before each id is stored (a header that undercounts its
    lines never writes past its block). More lines than it says, fewer,
    or a read the card failed is **not whole**: nothing of it shows, and
    the page says "Can't read this playlist". A line that is empty,
    longer than a path, not a path the index lists, or not a library
    track (a `tone:` line a computer wrote: `TrackCatalog::find()` answers
    a built-in id) is **hidden and kept** in the file (an add and its
    Undo, since step 2b, copy it byte for byte): a page shows and counts
    the library's tracks alone, each id
    under `trackCount()`, and the doc carries the index's `buildStamp()`.
  - **A Save** (`playlistfiles::create()`) is always a new file (2a's
    one write; 2b's add and its Undo rewrite one, below): a name in use
    is refused (`playlistname::sameName()`: ASCII letters case-blind,
    every other byte exact; the list sorts by `textfold::compare`), and
    so is the 201st. The stash's ids (the queue's in 2a; the picker's
    item since 2b, below) are taken as they were stashed: test tones
    left out and counted, an id with no
    path left out and counted, an unlisted entry written by the path it
    keeps, duplicates kept. Then `<id>.tmp` is written in 4 KB pieces on
    the file's 4 KB boundaries (`tagstore::writePiece()`'s rule), synced,
    closed, and renamed `<id>.txt` (`tagstore::replace()`: METADATA.md
    2.12.6). A failed write removes the tmp; a refused rename keeps it,
    whole, for the next listing.
  - **The listing** (`playlistfiles::list()`): one pass over the folder's
    names counts the `<id>.txt` and notes the tmps a cut write left; up
    to 4 of those are settled by 2.12.6's rule (`tagstore::settle()` with
    `playlist::check()`, the header and then exactly its lines, the last
    with its `\n`): alone and whole (a cut Save's, or a swap cut between
    its remove and its rename), promoted (the playlist appears); beside
    its `<id>.txt` on a chain of its own (an add's or an Undo's, cut
    before its swap), removed unchecked: the old file stands; on the
    file's chain (a rename cut half way), moved to a twin; torn, removed;
    no verdict (the card failed the read, its records damaged), kept;
    and that id's twins that share no chain any more are removed. **The
    purge** (since step 2c): the first pass counts the deleted
    playlists' files too (`<id>.del`, `Listed::trash`) and notes up to 4
    of them but the one the store's Undo record keeps (`list(..., keep)`:
    a delete's, while it lasts); once the tmps are settled each is
    retired by `tagstore::retire()` (2.12.6): removed, or, on a chain its
    `<id>.txt`, its tmp or a twin still uses, moved to a twin instead, so
    no chain in use is freed (on its `<id>.txt`'s, a delete's or its
    Undo's rename cut half way, the playlist stands; on a twin's alone,
    a deleted file that shared one, the playlist is gone and its bytes
    wait in the twins for a disk check); the rest wait for the next
    listing, past 4 or a retire the card refused (the listing goes on),
    `Listed::purged` counting what went. A
    second pass reads each header, its first line (a longer one its
    first 257 bytes, as above), into an 80 B
    `Entry`, 200 at most (the rest counted past the cap), sorted A-Z
    (`textfold::compare`, ties by id) by a heap sort, then the picker's
    order by the same sort (below), and counts the twins
    (`<id>.xl1`-`.xl9`) left once the tmps are settled (`Listed::twins`;
    0 in a listing that isn't Ok, so a read that fails part way never
    logs a part): beyond a settle's own id's, none is collected (a disk
    check on a computer frees them: the owner's call 29 of 2b's plan),
    and each listing that finds any logs them. One block of 32 B and 81
    B for each `<id>.txt` the first pass counted (the 80 B `Entry` and a
    byte of the picker's order; 28 B and 80 B in 2a; the bad and the
    unread ones too, up to the cap), 16 KB at 200. **The view tile's count** is one
    pass over the names, no file opened (`playlistfiles::count()`),
    cached for the index until a listing or a Save sets it anew, or,
    since step 2c, a delete or the Undo of a delete or of a new playlist
    makes it unknown (the next ask passes over the names again); a
    pass that failed is not made again on that mount until one of those,
    nor asked while no card answers
    (`sectordisk::cardOut()` with the guard's `foreign` unset: each FatFs
    call would try the card's init again, about 0.6 s), since the tiles
    ask at every touch while up.
  - **The picker's order** (2026-12-09, step 2b: `Catalogue::recent`,
    the listing's last part): a byte a playlist after the entries, each
    an index into them, the last added to first, then the rest A-Z. A
    playlist that holds tracks ranks by its `seq` (a Save or an add
    moves it past every other; since step 2c an edit, a rename or a
    delete keeps it), descending; one with no tracks (made empty by the
    view's New row, emptied again by an add's Undo, or since 2c by a
    Remove of every track that leaves no line) and one
    of seq 0 (a computer's) key 0, so they come after, by place: A-Z.
    Pure seq would put a playlist just made empty above every one added
    to, and the A-Z part would never show (the owner's call 20). A heap
    sort again, ties by place. `recent` is null only when the first pass
    counted no `<id>.txt` (the block has no room); a list of 0 whose files
    were all bad or unread still has one, read by `count`. The console's
    `Y` prints its first 10 ids. (The example: 14 files, 1,166 B: 32 + 14
    × 81.)
  - **The picker's item** (step 2b; the store's stash, 2a's "Save as a
    playlist..." tracks before it): `PlaylistStore::stash(n, offered,
    label)`, made at the tap that asks for the picker (`UiHost::
    playlistStash()`) and filled at once: the ids, their first 5,000 (4 B
    each, exactly the count, the index's `buildStamp()` noted), `offered`
    the item's whole count (the "m" of "Added n of m"; at least n) and
    `label` the picker's line under its title, copied into the store
    (128 B, cut at a character boundary): a Library item's as its hold
    sheet's title, made for the picker's 274 px ("Discovery, 14 tracks",
    a track's "Lanterns Over the Water, 1 track": `librarytext::holdTitle()`,
    `library.hold_title`'s "one" form), the Queue's "12 of 16 selected"
    or "Queue, 16 tracks", the console's "the console's Yn" or "the
    console's Ya". One stash at a time: a new one drops the old first
    (and a picker left without one closes: the UI's Library, "The
    playlist picker").
  - **An add** (`playlistfiles::add()`, `PlaylistStore::add()`: the
    picker's pick, the console's `Ya<8 hex>`) appends the stash to
    playlist `id`, a stream copy of its file: its header new, its lines
    kept byte for byte (those the library doesn't list too), then the
    new tracks. Before any card call, one PSRAM block of the add's own
    holds the new tracks' table (room for an 8 B `{hash, place}` for each
    id, filled for those with a path, then a bit for each id: n × 8 +
    ⌈n / 8⌉ B, 40,625 B at 5,000):
    test tones and ids with no path left out and counted (`create()`'s
    rule; their bits set), the rest hashed (FNV-1a 32 of its path) and
    sorted by a heap sort. The old file is opened then (before any
    `prepareTmp()`: with its `.txt` gone and a whole tmp its only copy,
    that would remove it) and read twice. **Pass A**, read only, 4 KB at
    a time through the write's gather buffer: the header (parsed, its
    name trimmed and checked: else not a playlist's, `Bad`), then each
    line hashed and looked up among the new tracks; every hit is
    confirmed against the track's path, byte for byte, so a collision
    never drops a track, and two of one track are both found (dedupe by
    path against the playlist's lines; repeats within the item go in,
    both copies, as a new playlist keeps them: the owner's call 17). A
    line past the header's count is `NotWhole`, and a read the card
    failed (`CardFailed`) or damaged records (`Bad`) are said before a
    short count (`NotWhole`), which they can look like: a file a page
    couldn't read is never rewritten. Then what goes in: the new tracks
    not found, in the item's order, as many as fit under 5,000
    (`capped`: the rest, and the item's own past 5,000); none, nothing
    written and no seq moved: `Full` when some weren't in it, else
    `Already`. **The header** is new in the same `playlist::Header` (the
    old numbers kept in locals): `tracks` the old count plus the added,
    `seconds` the old sum carried from the old header (not looked up
    again: a `findTrack` a line, about +0.4 s at 5,000, the owner's call
    22) plus the added tracks' known lengths, `untimed` the same, `seq`
    one past the listing's highest and the file's own, the name trimmed
    (a computer's header with spaces at its name's ends, or numbers
    written otherwise, comes back canonical: call 28). Since step 2c an
    `<id>.del` beside the file is retired then, before anything is
    written (`io::settleTrash()`: "A delete", below). **Pass B**:
    `<id>.tmp` prepared and created (`touched` from here: the folder may
    have changed), the header, the old body byte for byte from the end of
    the old header line (`LineReader::consumed()`), 4 KB at a time (one
    `f_read` of up to 4 KB into the gather buffer's free part, whole
    sectors direct), its `\n`s counted, its last line's `\n` ensured (a
    listing calls a tmp without it torn); a count that isn't the old
    header's (a computer writing to it during the call) fails it; then
    the added tracks' paths. **The swap** (`swapIn()`): flushed, synced
    and closed (FatFs's close reports a sync that failed), the old file
    closed (never `replace()` with it open), the table freed, then
    `tagstore::replace()`: the old file removed, or renamed to a twin
    when it shares a twin's chain (2.12.6), the tmp renamed `<id>.txt`.
    A swap that failed is settled at once by 2.12.6's rule: the tmp
    alone and whole, promoted (Ok); on the file's chain, moved to a twin
    (Ok all the same: the file is the new one; its line says so); else
    `Failed`, the old file or the whole tmp for the next listing. A cut
    at any step leaves the old file or the whole new one, never a torn
    one (test_playlist_files' cut tests, at every step, over four
    starting files). Nothing is written on any outcome but Ok, or
    `Failed`, `CardFailed` and `Bad` once the tmp was prepared (`Bad`: a
    tmp written and removed, the file as it was). On Ok the store keeps
    the Undo's record (since step 2c its one record becomes the add's,
    and a `touched` failure drops it: "The Undo record", below), consumes
    the stash and closes a held page of that
    playlist; on Ok, a `touched` failure or `Missing` it frees the held
    list, news (the shown page reads anew: the UI's Library, "The store's
    news"). Its line: `[playlist] added to ...` or `not added to ...`.
  - **Its Undo** (`playlistfiles::undoAdd()`; the toast's Undo, the
    console's `Yu`; `PlaylistStore::undoAdd()` in 2b, `undo()` since step
    2c): the store keeps the last add's record, a 40 B
    `playlistfiles::AddUndo` (no block: the
    old header's four numbers, the old body's bytes as the add copied
    them, the new header line's bytes, the new file's size, seq and
    count) and the card's mount it was made on (sectordisk's
    `remounts`: another mount may be another card, or this one written
    by a computer); since step 2c it is one kind of the store's one
    record ("The Undo record", below). The Undo takes the add back only if `<id>.txt` is
    still as the add left it, its size, its header line's length, its
    seq and its count (a later add moves the seq, or the size once the
    seq is at its top, and a Remove the size and the count; since step
    2c a move, or a rename to a name of the same length, keeps all four,
    which this check can't see: the record goes at every later write
    instead, below), else `Changed`, nothing written; then the
    old header (its name the file's) and exactly the old body's bytes,
    copied from after the new header line, through the tmp and
    `replace()` as the add's (cut-safe the same; a copied body whose line
    count isn't the old one is `Changed` too, its tmp written and
    removed; since step 2c an `<id>.del` beside it retired first, as the
    add's). The file is then as before the add, byte for byte for one
    the player wrote (a computer's keeps the canonical form the add gave
    its header, the old numbers in it, and the `\n` the add gave a last
    line), and its old seq is back: the picker's
    order is as before (the owner's call 7). The record goes once
    `undoAdd()` has run, whatever it answered, or with another mount's
    `Changed`, and an Ok add replaces it (since step 2c any change that
    reached the card replaces or drops it); any other answer before a card
    call keeps it: the fence or the card held (`Refused`) and no memory
    keep the toast's Undo (the UI's Overlays), which, or `Yu`, takes the
    add back once the fence lifts or memory comes back; no card
    answering (`CardFailed`, no FatFs call) puts the amber "not saved"
    in the toast's place, and the card's return is a remount, which the
    record then answers `Changed`; the toast's Undo of another playlist
    than the record's says "Nothing to undo", the record kept for its
    own. Its line: `[playlist] undone: ...` or `not undone ...`.
  - **An edit** (since step 2c; `playlistfiles::rewrite()`, lib/core
    PlaylistRewrite; `PlaylistStore::remove()`, `move()` and `rename()`
    in `app/PlaylistStoreEdits.cpp`: a page's Remove and ▲ / ▼, the
    rename pad's Save, the console's `Yx`, `Ym`, `Yr`) is one rewrite for
    the three, against the doc the page read (the console's forms, and a
    rename of a playlist no page holds, read one for the call), written
    at the tap (step 2c's
    decision D1). Its plan is lib/core PlaylistEdit's (pure, host-tested
    in test_playlist_edit): a Remove's order is the unticked rows,
    ascending (`playlistedit::planRemove()`); a move is the canvas's
    `move()` (`planMove()`: each ticked block not at the edge goes one
    place up or down as a whole, the row it passes to its other side; a
    block at the edge stays), `canMove()` says whether a move that way
    changes anything, `moveTicks()` moves the ticks with their rows.
    **The new body** is runs of the old file's own lines, copied by
    offset through the doc's line map (`playlistedit::runs()`): each kept
    row, in its new place, brings its segment, the lines between the
    previous kept row's line and its own (the hidden ones: a `tone:`
    line, a gone path, an empty line), its own last; the lines after the
    last kept row stay last. So a line the library doesn't list travels
    with the row it preceded and, when that row is removed, stays where
    it was (it joins the next kept row's segment: step 2c's call 28);
    a removed row's line is never written; no id is turned back into a
    path (a computer's `\r\n` or `a//b` line is copied as it is).
    **Before any write** the inputs are checked (the counts, the map
    and a dry run of the runs before any card call, a move's order a
    permutation before its tmp: a caller's mistake is `Failed` with
    nothing written). The old file is
    opened then (before any `prepareTmp()`, as an add's) and must be as
    the page read it, its size (`Doc::fileBytes`), its header line's
    bytes, count, seq and name, else `Changed`, nothing written. **The
    header** is new in the same `playlist::Header`: the count less the
    removed rows, their lengths taken off the time (looked up now, the
    DurationBook's, else the catalog's hint; one not known takes one off
    `untimed`; never below 0), the seq kept (no add: step 2c's call 8),
    the name the new one or the file's trimmed (a computer's header
    comes back canonical). An `<id>.del` beside the file is retired
    (`io::settleTrash()`, "A delete" below), then the tmp: the header,
    then each run 4 KB at a time through the gather buffer
    (`io::FileSink::copy()`: one `f_read` of up to 4 KB into its free
    part, whole sectors direct), its `\n`s counted and its last byte
    checked: every line ends in `\n`, the file's last too (one missing
    there is written: a tmp without it is torn); a run that isn't so
    (the file changed under the same size and header) is `Changed`, the
    tmp removed. The swap is the add's (`io::swapIn()`: 2.12.6; a cut at
    any step leaves the old file or the whole new one, test_playlist_rewrite's
    cut tests). **The new doc** is built as the file is written, a PSRAM
    block of its own (never the write's: `swapIn()` frees that before
    its `replace()`): the ids in their new order, each line's new place,
    each row's line, the counts, the name; on Ok the store swaps it in
    for the doc the page holds and frees the old one (no news for the
    page: only a list it held and freed is news; the tests' property:
    the new doc equals a read of the new file). Anything else leaves the
    old doc and the ticks as they were; a write that may have changed
    the file (`touched`) or a file not as read closes the doc, so the
    page reads its file again (the UI's "The store's news"). `Nothing`:
    nothing ticked, or a move that changes nothing; `Same`: a rename to
    the name it has (nothing written). **A Remove** keeps its Undo: the
    store reserves the record's block (10 B a removed row:
    `UndoSlot::reserve()`) beside the call's order (2 B a row) and
    `Work` before any card call, and with no memory for any of them
    nothing is written (`NoMemory`: a Remove has its Undo or isn't made,
    step 2c's call 13); on Ok the record is filled from the old doc and
    the new one (`playlistfiles::fillRemoveUndo()`: each removed row's
    line, its id, and the byte its line goes back before in the file as
    the Remove left it). **A move** has no Undo of its own and drops the
    last change's (it would take the moves back too: step 2c's call
    10); its ticks follow their rows (`moveTicks()`), and its line
    counts the ticked rows that moved (`playlistedit::tickedMoved()`: a
    block left at the edge isn't one). **A rename**: the name trimmed
    and checked (`playlistname::valid()`, else `Bad`), "in use" against
    the held list (the rename pad's: only this store writes the folder
    while the card is in) else a listing made for the call, by
    `playlistfiles::takenBy()` (ASCII letters case-blind, both names
    trimmed, its own id excepted: `Taken`, the other's id in
    `Edited::other`; a create asks it too since step 2c, so a computer's
    " Road trip" is in use for "Road trip": step 2c's call 19); then
    the rewrite with every row as it is and the new name (its header's
    new length moves every offset, which the new doc already has). Its
    lines: `[playlist] removed ...`, `moved ...`, `renamed ...`, or `not
    removed from ...`, `not moved in ...`, `not renamed ...`, "(read
    again)" after them when the doc was closed.
  - **A delete** (since step 2c; `playlistfiles::trash()`,
    `PlaylistStore::erase()`: the delete dialog's Delete, the console's
    `Yd`) rewrites nothing: `<id>.txt` is renamed `<id>.del`, put aside
    for its Undo, which renames it back (`untrash()`: its id, its bytes,
    its seq and so its place in both orders, as they were: step 2c's
    call 14). Before the rename a leftover `<id>.tmp` is settled
    (`prepareTmp()`: a whole one left beside a trashed file would be
    promoted by the next listing, the playlist back) and a stale
    `<id>.del` retired. A rename FatFs refuses is followed by a look at
    both names: both there (cut between its two directory writes, one
    chain) and the `.del` is retired at once, to a twin (the playlist
    stands, and no later `replace()` frees the chain the `.del` names),
    `Failed`; only the `.del`, done after all. **The purge**: the next
    listing retires the `<id>.del` files, up to 4 a listing, but the one
    the store's record keeps ("The listing", above), so a power cut or
    a restart with the toast up leaves the delete standing, purged at
    the next listing; a new id is
    never one a `.del` holds (create()'s third question). **Every write
    to a live `<id>.txt`** (an add, an edit, the Undo of an add, a rename
    or a Remove) first retires an `<id>.del` beside it
    (`io::settleTrash()`, after the file's identity check, before
    `prepareTmp()`): `replace()`'s remove of the old file asks only the
    tmp and the twins, and would free a chain a `.del` still names (a
    rename cut half way; or a `.del` on a chain of its own a computer's
    copy or a disk check left); one it can't retire is `Failed` (its own
    question the card failed: `CardFailed`), nothing of the playlist
    written. The cut cases are test_playlist_files' (a delete and its
    Undo cut at every step, over starts with a stale `.del` and a half
    rename's) and `retire()`'s test_tag_store's. On Ok the store sets
    the record to the delete's, closes a held doc of it, frees the list
    (news) and forgets the view tile's count. Its lines: `[playlist]
    deleted 0000002a "Road trip": put aside as 0000002a.del (its Undo
    kept), in 18 ms`, `not deleted 0000002a: ...`.
  - **The Undo record** (since step 2c; lib/core
    `playlistfiles::UndoSlot`, host-tested in test_playlist_rewrite;
    `PlaylistStore::undo()`): one, the last change's, of five kinds
    (`playlist::UndoKind`): an add's (the `AddUndo` above), the picker's
    New's (`Made`: the file as made, its size, header line's bytes, seq
    and count), a rename's (the file as it left it and the old name), a
    Remove's (the file as it left it, the header before it, the index's
    `buildStamp()`, and a block: each removed row's place, id and line,
    10 B a row, up to 50 KB) and a delete's (its id): a 144 B
    `playlistfiles::Undo` (152 B on a 64-bit host), with the card's mount
    it was made on. **Every store write that reached the card replaces or
    drops it**: an add, a rename, a delete, a Remove and the picker's New
    (or `Yn`) set their own, the one before dropped; a move, the
    Playlists view's New and `Ye` (an empty playlist) drop it; an add,
    an edit or a delete that failed once the folder may have changed
    (`touched`) drops it; a refusal, `NoMemory`, a failure before any card write, `Taken`
    and `Same` keep it. Why every write: a move keeps the seq, the size,
    the header's length and the count, so an add's or a Remove's
    identity check would pass over a file a later move reordered
    (test_playlist_rewrite's case), and its Undo would take the moves
    back too; with one record, "the last change's", no Undo reaches past
    a later write (the queue's one level; step 2c's call 9: `Yu` after
    the Playlists view's New finds nothing to undo, `[playlist] not
    undone: nothing to undo (no change's record)`, where 2b's undid the
    last add). **Its Undo** (`playlistfiles::undoChange()`, by kind): an
    add's `undoAdd()`, as above; a rename's the same with the old name
    (`undoAdd(..., name)`: the file as the rename left it, then the old
    header and the body byte for byte); the picker's New's `unmake()`
    (the file as made, then `trash()`, no record: the next listing purges
    it); a delete's `untrash()` (`Changed`, nothing done, when an
    `<id>.txt` is there; `Missing` with no `.del`; a rename back cut half
    way, the `.del` retired at once and `Ok`, the playlist back, or
    `Failed` if that retire is refused); a
    Remove's `undoRemove()`: the file as the Remove left it (its size,
    header line's bytes, seq and count, and the record holding
    together), then one pass, the header before (its name the file's,
    trimmed) and the file's own lines copied by offset, each removed
    row's path put back before the byte it held as `catalog.path()`
    gives it (byte for byte for a file the player wrote; a computer's
    `\r\n` or `a//b` line comes back as the player writes it, the same
    track: step 2c's call 12), through the tmp and the swap. **Asked**
    (the toast's Undo with its playlist's id, `Yu` with none:
    `UndoSlot::ask()`): no record, or another playlist's than the
    toast's, `Nothing` (the record kept for its own); made on another
    mount (but a delete's: a rename back is safe whatever happened since)
    or a Remove's made over another index (its ids name other tracks
    now), `Changed`, the record dropped; refused before any card call
    (the fence, the card held, no card answering, no memory), kept, as
    2b's. **Once the card was asked** the record goes
    (`UndoSlot::answered()`), but a delete's is kept on `CardFailed` and
    `Failed`: its `.del` may be the only copy, which the listings keep
    while the record names it (or, a rename back cut half way whose
    retire was refused, the playlist is back with its `.del` on the same
    chain), so `Yu` tries again once the card answers
    (`untrash()` answers `Changed`, nothing done, if a try's rename did
    land; step 2c's call 33). **The fence** drops a Remove's record
    (`PlaylistStore::fenced()`, from main.cpp's `enterFence()`: its block
    is in the memory check's `alsoFreed`, which counts only what the
    fence gives back, and after the build its ids are another index's
    anyway: step 2c's call 34), and so does the memory check's
    give-back; the others have no block and stay. Its toast's end, `g0`
    (but a Remove's, once the update it starts reaches the fence),
    another screen and the dark keep it (`Yu` works after the toast, as
    2b's: step 2c's call 11); a restart loses it (RAM; a `.del` left
    is purged by the first listing). After an Undo that asked the card
    and answered `Ok`, `CardFailed` or `Failed`, the store frees the held
    list and closes a held page of that playlist (news), and a delete's
    or a new playlist's makes the view tile's count unknown. Its lines:
    `[playlist] undone: a remove of 0000002a, 24 lines again, 2,214 B, in
    55 ms` (an add's "an add to 0000002a, 24 lines again", a rename's
    "its name back", the picker's New's "put aside (the next listing
    purges it)", a delete's "back as it was"), `not undone (a delete of
    0000002a): the fence (the Undo kept)`, `not undone: 0000001f nothing
    to undo (the last change was a remove of 0000002a: its Undo kept)`.
  - **What is held, and when** (each block PSRAM, the store's, given
    back at the end of what made it; the UI reads them anew at each draw
    and act, never keeps one): the list while the Playlists view or the
    playlist picker shows (read at its `enter()` and the view's switch,
    given back at its `leave()` and the switch away; an add, its Undo or
    a Save frees it, and since step 2c an edit, a rename, a delete and
    any Undo, news, and the page shown reads it again), or for the
    name pad's life when the pad's open read it (the pad owns it then,
    and its Save checks against it: one listing a Save; a rename's
    too); one playlist
    while its page shows (read at `enter()`, given back at `leave()`;
    since step 2c with its line map, 10 B a line, about 50 KB at 5,000,
    and replaced by the new file's at each edit), or
    for a Playlists row's sheet's act; the picker's item (above; the
    queue's ids for 2a's "Save as a playlist...") from the tap that asks
    for the picker until an add's or the pad's Save's Ok consumes it or
    the picker closes (the UI's edge: no tab keeps a picker, nor its
    item), at most 20 KB; and, the one block kept past its page, a
    Remove's Undo rows (since step 2c: 10 B a removed row, at most 50
    KB) until the next change that reaches the card, its Undo, an Undo
    asked on another mount or index, the memory check's give-back or the
    fence. For each call and never across a pass: a
    `playlist::Work` (4,866 B: a chunk, a line, a path, the write's 4 KB
    gather buffer), the folder's `FF_DIR` and `FILINFO`, and FatFs's own
    `FatFile` (about 4.1 KB; an add, an edit or an Undo holds two, the
    old file read and the tmp written), an add's table (40,625 B at
    5,000), and an edit's new order (2 B a row) and new doc (10 B a
    line, kept on Ok in place of the old): at
    most about 54 KB for one add at 5,000, beside the 20 KB item and the
    list; about 125 KB for a Remove at 5,000 lines with the doc it
    replaces and its record (ESTIMATED from the blocks' sizes: the doc
    50 KB, the new doc and the record 10 B a line between them, the
    order 10 KB, the call's I/O about 13 KB), and up to 50 KB more
    while the last change is an earlier Remove, whose record the slot
    keeps until the new one is set. The store's object is 504
    B of PSRAM (232 B in 2b, 56 B in 2a): the picker's line, 128 B, the
    item's whole count, and since step 2c the mount the held doc was
    read on and the Undo's slot (`UndoSlot`, 312 B: the record and a
    Remove's pending one, 144 B each, and their blocks' fields; 2b's
    last add's 40 B record with its mount before it), made in `setup()`;
    all it holds is in the library update's memory check (`alsoFreed`,
    the give-back: "The loop's pass").
  - **Refused**, the same everywhere (`PlaylistStore::refusal()`): no
    card FatFs (the flash fallback) or no store (no PSRAM at boot): no
    New playlist row, "Nothing here", a Save "Couldn't save it to the
    card"; behind the update's fence (no index: a playlist's ids are the
    index's): the fence's line, a Save "Updating the library: a moment";
    while the card is held (another card in the slot, the guard's
    restart): nothing read (a list or a playlist already held still
    shows; the view entered then shows "Nothing here" under its New
    playlist row, a page "Can't read this playlist"), a Save the fence's
    "Updating the library: a moment"; on `uil<n>`'s synthetic library
    the UI asks nothing (but the playlist picker: below); a stash of
    another index (its `buildStamp()` moved under the picker, or under a
    pad over it): the same as the fence; no memory: `toast.no_memory`; a card question failed:
    nothing written, "Can't read this playlist" or "Couldn't save it to
    the card". Since step 2b, + Playlist… and Now Playing's Add to
    playlist… with no store are drawn and refused at the tap with the
    amber "Couldn't save it to the card" (as the Queue's Save as a
    playlist… since 2a: the owner's call 1), behind the fence with "Updating
    the library: a moment", nothing stashed; on `uil<n>`'s library +
    Playlist… says "A synthetic library: browsing only" as Play does, and Now
    Playing's menu refuses as before, but the Queue's Save as a playlist…
    works there (its ids are the card's: the picker lists the card's
    playlists and offers New, call 38); under a made-up stats view
    (`uiSx<n>`), + Playlist… is look only, as + Queue. An add: refused
    (the fence, the card held: "Updating the library: a moment"), the
    stash of another index (the same), no memory (its
    toast), every track in it already (the amber "Already in: Kitchen",
    nothing written), the playlist full (the amber "Playlist full: 5000
    tracks at most", nothing written), test tones or ids with no path
    alone (the amber "A built-in track isn't in the Library": tones are
    queued from the console only, call 19), the playlist gone, not a
    playlist's or not whole ("Can't read this playlist", nothing
    written), a write, a sync or the swap failed ("Couldn't save it to
    the card"). While no card answers (`sectordisk::cardOut()` with the
    guard's `foreign` unset, the tile's count's rule) the list (the
    view's, the picker's, the name pad's), a playlist (its page, a row's
    sheet's act), a Save, an add, an edit, a rename, a delete and an
    Undo make no FatFs call at all
    and answer as a card question that failed (the view
    "Nothing here" under its New playlist row, which still shows; "Can't
    read this playlist"; "Couldn't save it to the card"; a list or a
    playlist already held still shows), logged `[playlist] not listed:
    no card answers (the Playlists view)`, `[playlist] 0000002a not read:
    no card answers`, `[playlist] not made: no card answers ("Road
    trip")`, `[playlist] not added to 0000002a: no card answers`,
    `[playlist] not removed from 0000002a: no card answers` and
    `[playlist] not undone (an add to 0000002a): the card failed (no card
    answers: the Undo kept)`: once FatFs's mount has found the card gone, no act of the
    playlists tries its init again (each FatFs call would, about 0.6 s on
    the loop). A card put back is not seen by the
    playlists until another reader's remount (a track's start, the
    player's card-hold retry) or the console's `Y` and `Y<8 hex>`, which
    still ask. `cardOut()` is true as well
    while another card answers; the one such state the card hold leaves
    off (a remount's identity unread while the boot holds the card jobs:
    every write refused until a restart, which no remount replaces) is
    asked as any card is, since it answers reads: the view lists, a page
    and a row's sheet read, the tile's count is taken, and a Save asks
    the card and fails at its write ("Couldn't save it to the card", its
    `[playlist] not made: ...` line saying what failed), as
    `PlayHistory`'s flush tells the two apart. **Since step 2c** an edit,
    a rename, a delete and an Undo are refused the same ways (no store:
    `NoStore`; the fence or the card held: `Refused`; no card answering:
    `CardFailed`, no FatFs call), and besides: an edit of a
    playlist whose doc the store doesn't hold (`NoDoc`), of another
    index's doc or with ticks not over its rows (`Stale`), of a doc read
    on another mount (`Changed`: the doc closed and read again, the tap
    to be made again, since the ticks are places in the doc as it was
    read: step 2c's call 35), with nothing ticked or nothing to move
    (`Nothing`), with no memory for its order, its `Work`, its new doc or
    a Remove's record (`NoMemory`, nothing written); a file not as read
    (`Changed`, its header no longer a playlist's too), gone (`Missing`),
    its records damaged under the copy (`Bad`; a rename's doc read for the
    call: not a playlist's, `Bad`, or not whole, `NotWhole`); a write, a
    sync or the swap that failed (`Failed`), the tmp's preparation or a
    read the card failed (`CardFailed`), `touched` from the tmp's
    preparation on. A rename: not a name (`Bad`), the name in
    use (`Taken`), the name it has (`Same`), a listing that failed. A
    delete: no file (`Missing`), a rename or a retire refused (`Failed`).
    An Undo: none to undo, or another playlist's (`Nothing`), made on
    another mount or index (`Changed`), then what its write answers. What
    the UI says to each: the UI section's Library, "A playlist's edit
    mode", and Overlays' toast.
  - **Costs** (ESTIMATED from the house's figures, none measured for
    playlists yet; each read and write logs its ms): a 500-line page about
    60-70 ms; at the caps, a 5,000-line page about 0.5 s (a read and a
    `findTrack` a line, as the full queue's restore: METADATA.md 3.2.5),
    a 5,000-track Save about 0.4 s of writes (4 KB pieces at about 1
    MB/s: SWAP-MODE.md 7.2) with its sync and rename (and before them
    its id's three card questions a draw since step 2c, two in 2a and
    2b, 2-5 ms each), a listing of 200
    about 0.4-1 s (each file's open, 2-5 ms, and its first sector), at the
    view's way in and at a name pad's open when no list is held. Since
    step 2b (ESTIMATED as 2b's plan has them, its call 18): an add about
    0.07-0.14 s into a playlist of 50 lines, 0.15-0.25 s into 500, about
    1.1 s into one near 5,000 (its file read twice, pass A and pass B,
    and written once), with the listing the picker made at its way in
    (one listing for the add's seq: none more while it shows) and the
    one the page under makes after the pick; an Undo near the cap about
    0.8 s (read once, written once); a Playlists row's + Playlist…
    reads the folder three times (the view, the picker, the view again
    after it: 0.4-1 s each at 200 playlists, call 13). Since step 2c
    (ESTIMATED as its plan has them, step 2c's call 7; nothing of it
    measured yet): an edit (a Remove, a ▲ or ▼, a rename) about
    0.06-0.12 s a tap at 50 lines (mostly `replace()`'s fixed part,
    about 0.05-0.11 s), 0.12-0.2 s at 500, about 0.85-1.0 s near 5,000
    (its file read once, about 0.33 s, and written once, about 0.45 s),
    and a Remove's Undo the same; touch is read once a loop pass, so near
    the cap a second ▲ that lands and lifts inside a write isn't seen; a
    delete and a delete's Undo a few card questions and a rename; the
    rename pad's listing at its open as New's (0.4-1 s at 200); a page's
    read fills its line map in the same pass (no second pass, 30 KB more
    at 5,000). All on
    the loop, at the listener's acts, outside the write gate ("The loop's
    pass"): the steps' owner's call, the device's trial to measure them
    with music playing (a single-pass add the lever if one is heard;
    moves held in RAM and written once the taps rest, designed and not
    built, if the moves' stall is).
  - **The console** `Y...` (README's table; app/SerialConsole.h): `Y` a
    listing into a block of its own (each playlist's id, name, tracks,
    seconds, untimed and seq; the picker's order, its first 10; the
    files, the bad, the unread, past the cap, the tmps, the twins; since
    step 2c the deleted playlists' files, in the listing's line),
    behind the fence too, then what is held (the picker's item with its
    whole count and its line; since step 2c the last Remove's Undo
    rows) and the last change's record ("the last change: an add to
    0000002a, 24 -> 33 lines, seq 12 (Yu undoes it)", 2b's "the last
    add: 0000002a, ..."; since step 2c also "a
    remove of 0000002a, 3 rows (30 B) (Yu undoes it)", "a rename of
    0000002a ("Road trip" before) (Yu undoes it)", "a new playlist
    0000002a, 26 lines (Yu deletes it)", "a delete of 0000002a (its .del
    kept; Yu puts it back)"; "(made on an earlier mount: Yu finds it
    changed)" after a remount, but for a delete's; or "no change to
    undo", 2b's "no add to undo"); `Y<8 hex>`
    one file's header, its first 10 lines and the whole-file check (a
    header line past 257 B is read as the list, a page and `check()` read
    it: `[playlist] /.player/playlists/0000002a.txt: "<the name, cut>", 24
    tracks, 5,520 s (2 untimed), seq 7 (its line cut at 257 B)`; a long
    line that doesn't parse, `not a playlist's header: "..." (cut)`);
    `Yn<name>` a new playlist of the whole queue (main.cpp's: the queue
    is main's; refused while a picker holds the stash, which it would
    take, and behind the fence; its stash dropped after, whatever the
    create said), `Ye<name>` an empty one; `Ya<8 hex>` (main.cpp's too,
    2b) the whole queue, its first 5,000, added to that playlist as a pick
    adds (its stash "the console's Ya", refused as `Yn` is and with the
    queue empty, dropped after; exactly 9 characters with the `a`, so `Y`
    and 8 hex digits that begin with `a` is still a file's dump), its
    Undo's record kept; since step 2c the edits (`editCommand()`, its
    parse off `command()`'s frame): `Yx<8 hex> <rows>` those rows
    removed (1-based, as the page numbers them: `3`, `3-7`, `1,4,9`,
    `1-3,7`), `Ym<8 hex> <rows> u|d` those rows moved one place up or
    down, `Yr<8 hex> <name>` renamed, `Yd<8 hex>` deleted, put aside
    (exactly 9 characters with the `d`: `d` is a hex digit, so `Y` and 8
    hex digits that begin with it is still a file's dump); `Yx` and `Ym`
    act on the held doc if it is that playlist's, else read one for the
    call (a held doc of another given back first), and every form closes
    the doc after (`changed()`: whenever it wrote or may have, or read
    the doc for the call), so a
    shown page of it reads again and its edit mode is reconciled (a
    rename keeps its ticks, its header's new name drawn; a move clears
    them: the rows' order changed; a delete ends it: "Can't read this
    playlist"); `[playlist] Yx: row 30 past 0000002a's 24`, else the
    form's help; `Yu` the last change's Undo, whichever kind and
    playlist it was (an add's only, in 2b; the store's, asked before its
    card-held check: its own line says why it can't); `Yg` the give-back as the
    memory check runs it (main.cpp's `playlistsGiveBack()`, then
    `Ui::dropSearchPages()`: a picker left without its item closed, a
    page shown read again there, logged `[ui] playlists: read again
    under the page (the memory check's give-back)`). No whole-folder
    check: it would hold the
    loop for up to 200 files of 5,000 lines. The UI's `uiY...` is the UI
    section's (Console). The lines:

    ```
    [playlist] listed 12 playlists (14 files: 1 not a playlist's, 1 unread) in 38 ms, 1,166 B held (the Playlists view)
    [playlist] listed 11 playlists (1 deleted playlist's file purged, 1 kept for its Undo) in 36 ms, 923 B held (the Playlists view)
    [playlist] no playlists yet (no /.player/playlists): 32 B held (the Playlists view)
    [playlist] the list given back (1,166 B): the Playlists view left
    [playlist] not listed: no card answers (the Playlists view)
    [playlist] 0000002a "Road trip": 24 lines, 22 shown, 2 not in the library, read in 12 ms, 364 B held
    [playlist] 0000002a not read: not whole (24 lines said, 23 there) in 9 ms
    [playlist] 0000002a not read: no card answers
    [playlist] 0000002a given back (364 B): its page left
    [playlist] 26 tracks stashed (104 B) for the picker: "Queue, 26 tracks"
    [playlist] the stash given back (26 tracks, 104 B): the picker closed
    [playlist] made 0000002a "Road trip": 24 tracks (of 26: 2 test tones left out), 92 min, seq 7, 3,112 B, in 41 ms
    [playlist] not made: "Road trip" is in use (0000001f)
    [playlist] not made: no card answers ("Road trip")
    [playlist] added to 0000002a "Road trip": 9 of 14 (3 already in it, 2 test tones left out), 33 lines now, 1 h 41+ min, seq 12, 3,880 B, in 64 ms
    [playlist] not added to 0000002a "Road trip": already in it (12 of 12)
    [playlist] not added to 0000002a "Road trip": full (5,000 lines)
    [playlist] not added to 0000002a: the fence
    [playlist] the list given back (1,166 B): an add changed the folder
    [playlist] removed 3 from 0000002a "Road trip": 24 -> 21 lines (2 not in the library kept), seq 7 kept, 1,872 B, its Undo kept (30 B), in 63 ms
    [playlist] moved 2 rows up in 0000002a "Road trip" (places 4-6), 24 lines, seq 7 kept, 2,104 B, in 58 ms
    [playlist] not moved in 0000002a: changed since it was read (read again)
    [playlist] renamed 0000002a "Road trip" -> "Kitchen": 24 lines, seq 7 kept, 3,112 B, in 41 ms
    [playlist] not renamed 0000002a: "Kitchen" is in use (0000001f)
    [playlist] deleted 0000002a "Road trip": put aside as 0000002a.del (its Undo kept), in 18 ms
    [playlist] undone: an add to 0000002a, 24 lines again, 3,112 B, in 52 ms
    [playlist] undone: a remove of 0000002a, 24 lines again, 2,214 B, in 55 ms
    [playlist] undone: a delete of 0000002a, back as it was, in 9 ms
    [playlist] not undone (an add to 0000002a): changed since
    [playlist] not undone (a rename of 0000002a): the fence (the Undo kept)
    [playlist] not undone: 0000001f nothing to undo (the last change was an add to 0000002a: its Undo kept)
    [playlist] the fence: the last remove's Undo (0000002a, 30 B) given back
    [playlist] 14 files in /.player/playlists (the view tile's count) in 3 ms
    [playlist] the library update's memory check: 1,664 B given back (the list, a playlist, the picker's item, the last remove's Undo)
    ```

    A listing that met a cut write's tmps says how many, and how many it
    promoted, in one line (not each tmp by its id): `[playlist] cut
    writes' leftover tmps: 1 (up to 4 settled a listing), 0 promoted
    (whole, no txt); the others removed (torn, or beside their txt: the
    old file kept), moved to a twin, or kept (no verdict)`; one that
    finds twins, `[playlist] 1 twin (.xl1-.xl9) in the folder: a cut
    rename's names on a shared chain (cross-linked with a playlist's file
    or another twin); the card wants a disk check (not collected)`. An
    add, an edit or a rename whose swap failed and was settled by moving
    the tmp to a twin ends its line `(the swap failed, the tmp settled:
    quarantined, 1 twin: the card wants a disk check)`; a stash of an item past 5,000
    ends its line `(of 19,443: the first 5,000)`. The times above are
    examples, not measures (none is measured yet).
- **SD access while playing**: the index cache and the queue file are
  written and read in pieces of at most 4 KB (`storage/FileStream`): one
  `f_write` holds the FAT volume's lock for its whole length, and the decoder
  reads the playing track through that lock, so a g0 rebuild's cache save
  (blocks of hundreds of KB at 10,000 tracks) never makes it wait long.
  With no saved queue, it's the whole library (artist, album, track order;
  past 5,000 tracks, its first 5,000), without the built-in test tracks
  (`qb` queues those); with no card, it's empty.
- **Internal RAM**: the old `std::vector<Track>` library and its playlist copy
  cost ~86 B of internal RAM per track per copy (13 KB for 77 tracks, and
  impossible at a few thousand). Now the library, the queue and its undo are
  in PSRAM; the boot log's `[lib] library + queue` line and `[heap] library`
  show what is left in internal RAM, and `[heap] playing` the figure while
  playing. The `[heap]` lines' and `[stats]`' lowests (`min=`, `pmin=`;
  app/Diagnostics): internal RAM's since the boot (the scroll lab's
  `(ever …K)` too: `diag::lowest()`, since heap_caps' own minimum counts
  only from its window's last reopen); PSRAM's since
  `setup()`'s first line in its stage lines, and from its end on the
  running player's (`diag::restartLows()`, one `[heap] PSRAM's lowest
  free: …` line between): heap_caps' since-boot PSRAM minimum reads 0 B
  from the first line on, the IDF's and the Arduino core's init
  (METADATA.md 3.5). The boot's lowest comes where a play, the link, the
  card worker and the link's set-up meet (OPUS.md 2.1, "G5 since the card
  worker"): the walk now waits through the headphones' radio link being
  set up and for AVRCP, and malloc's limit of 4,095 B puts the play file's
  4 KB stdio buffer in PSRAM ([Build notes](#build-notes)).
- **Auto DJ** ([AUTODJ.md](AUTODJ.md)): `setup()` makes `app/AutoDj`
  after the library and the queue: its settings (NVS `autodj`), the
  engine's one block (19,016 B), and the index the card's root names,
  opened and checked against the root's COMP entry (1-2 small reads:
  5.5-6.5 ms MEASURED on 2026-10-13, at 19,410 rows),
  Auto DJ on or off. The join (the index's rows to this library's track
  ids and its filters, AUTODJ-INDEX.md 11.2) runs only while Auto DJ is
  on: when it is switched on, after the UI's first frame at a boot with
  it on, after each library update's Live, and after a remount that found
  another index. Switched off, the join is given back (155,284 B at
  19,410 tracks, MEASURED 2026-10-13), so a listener who never uses Auto
  DJ keeps that PSRAM. All of it is in PSRAM; internal RAM holds
  main.cpp's pointer. The join's Folders and Hash phases (each folder's
  path hashed once, each track's hash from its folder's) are
  `lib/core/PathHashWalk`'s (`pathhash::Walk`, with `trackPathHash()`),
  the walk the listening stats' map takes too (LISTENING-STATS.md 6.2):
  one hashing rule, the join's output unchanged (`test_autodj_join`).
  The join doesn't begin while the listening stats hold a block: the
  boot scan's, or an ask's (Hr, Hl, Hw, Hp; the stats pages' asks, S3a's
  made by S3b's pages, and Hv, Hn, Hu, but not their held snapshot:
  `Env::statsHold`); and a rank
  waits for a join that works or is due (`AutoDj::joinPending()`).
- **Waveforms** ([WAVEFORM-INDEX.md](WAVEFORM-INDEX.md) 11): `app/Waves`,
  a member of the `Ui`, takes the path and the row the boot's root names,
  and opens nothing. Now Playing wants its track's path hash, with no card
  read (`lib/core/WaveState`). The read is a step of the card worker, in the
  covers' lane (`ScanScheduler::Job::Wave`): the file opened through FatFs,
  checked against the root's row, its slots searched (4 or 5 small reads,
  WAVEFORM-INDEX.md 6), the bars reduced, the file closed. So no file stays
  open between reads, and a remount leaves nothing stale: `Waves::remount()`
  reads the root again and asks again. The FIL's 4.1 KB of PSRAM is the job's,
  kept, so an open can't fail for want of memory. One record is kept, so a
  repaint reads no card. A file that isn't on the card, or fails its checks, is
  one `[wave] index ...: ABSENT` line, and plain lines until a remount or the
  next boot. An open the card fails is a failed read, as a slot's: read again
  once, 2 s on, then none for that track. A library update needs nothing: the
  key is a path hash, not a track id. All of it is in PSRAM.
- **Listening stats** ([LISTENING-STATS.md](LISTENING-STATS.md) 5.6, 5.14,
  6.7, 9.7, 11; Storage above): a fixed resident set, in internal RAM since
  2026-11-17 (5.14's "Moved to internal RAM"). The glue's object
  (`statsglue::Glue`: the fold's HEAD, MARK's first 16 rows and the 40
  records, the store's and the session's state) is `app/ListeningStats`'
  `.bss` (`s_glue`), made with placement new at `PlayHistory::begin()` in
  `setup()`, after Auto DJ's, and never destroyed: 2,008 B on the device
  since the PSRAM fix (1,992 B as moved),
  held to at most 2,048 B by a `static_assert` (the core2 builds check
  it), whatever the card holds, and the stats' only internal RAM. Static,
  not an internal-heap carve: it never splits a free block the card
  worker's stack, A2DP's buffers or a track's decoder buffers would have
  taken, and it can't fail; it does shrink the DRAM heap above `.bss` by
  its size (`_heap_start` to 0x3FFE0000: 79,040 B, 2,344 B less than S0's
  build), and `heap_caps_malloc()` tries the internal heaps in address
  order, so a carve that fit at that heap's end can go to the next
  internal heap (the plan's internal-RAM review). A card with more than 8
  MARK rows (each new player or NVS erase adds one) gets one block more
  at the boot's read, its rows and 8 more, where PSRAM's heap puts it
  (`statsglue::Memory::keep`: plain `psramAlloc`, fix G), kept for the
  session: on the internal heap its size, the card's, had no bound. The
  budget is internal RAM's margin, counted as the build's `.dram0.bss`
  over main's (2,344 B over S0's since the PSRAM fix: the object, the
  rework's 96 B of statics, `Ht`'s 8 B, the hold's 232 B; 2,096 B as
  moved): from the lowest figures then held with the
  headphones linked (METADATA 3.8's, 2026-11-04), OPUS.md's G5 steady
  50 KB was expected to hold with 0-1 KB to spare (`ram=52K`:
  51,152-52,175 B), a card job under a Bluetooth play 364 B over 42 KB
  (45,468 B: 43,372 B), and a whole Rescan's scan (`min=43K`) to come
  under 42 KB. At those figures 3,200 B would have put the steady figure
  and the card job under, so the records are 40, not the design's 96,
  and their save comes each 24 plays. Measured since (2026-11-17, the
  move's re-run, main's firmware beside it in the same sequences): with
  the headphones linked and a real A2DP stream, steady `ram=` 56K (main
  58K) and the session's lowest 49,124 B, in a whole Rescan (main
  51,000 B), so both of G5's floors hold with about 6 KB to spare (main
  now reads about 6 KB over 3.8's figures) in that sequence, the link
  first and a real stream. In G5's play-before-link order (OPUS.md 2.1;
  MEASURED 2026-11-19) main 89188f4 read 35,916 B since the boot, main
  987216f 45,140 B in silent mode and 52,872 B on a real stream, and the
  merged build (985f4a9) 42,808 B and 50,764 B: by the owner's call the
  session floor counts the real stream's figure, silent mode's, 200 B
  under, recorded beside it. On the speaker PSRAM was
  main's to the byte at every `D` and join line of those runs, whose
  folds ended before the first frame, and internal RAM 2,180-2,192 B
  under main's at the boots' lines from the library's load on. B1
  (2026-11-17) then found the largest free block split for the session
  where the first frame or a queue came inside the boot's hold (589,812 B
  against main's 638,964 B at the join; 442,356 B after a full-log boot):
  the free block the hold's blocks left above them took those carves.
  With fix A + G (below) PSRAM is main's to the byte on those boots too
  (device-checked 2026-11-18, the plan's runs c1-i3m2 and c1-i1), but for
  c1-i1's after-stop `D`: the card's boot validation walk, carving while
  a decoder was open, split it there as it splits main's (the plan's
  C3/M3). Under #64's 4,095 B malloc limit ([Build notes](#build-notes)),
  which puts each File's 4 KB stdio buffer in PSRAM, PSRAM stayed main
  987216f's to the byte (2026-11-19, the plan's C4/M4 and visit A), a
  track's buffer opened inside the hold among those runs (visit A's
  s1mv-a3). Nothing else is held between saves, and nothing of the stats is
  in PSRAM between calls but the boot's scan's blocks (and MARK's block
  on a card past 8 rows); with the hold's caps closing the free block above them,
  PSRAM's layout is main's once the hold ends on a card of 8 MARK rows or
  fewer, and a library update needs nothing of the stats: nothing given
  back, nothing read again. The console's looks that read
  the card (`H`'s card part, `Hd`, `Ht`) carve a save's work memory, so
  they wait for a pass the write gate lets through, in `Hs`'s turn, and
  never behind the update's fence. The stats' work is the loop's, so
  none of the card worker's Bluetooth waits (a radio link's set-up,
  AVRCP: "The card worker's jobs", above) holds it: a save can run while
  a link is set up (READ, not measured; the plan's 5.14, "S1 and #64's
  waits"). The transients: each read's and save's work memory
  (`statsfile::kWorkBytes`, 11,456 B: the writer, its plan, the merge's
  readers, a 4 KB buffer and two of 2 KB) and a 4,148 B FatFile for each
  file open (`FatFs::open()`'s `psramNew<FatFile>`), carved and given
  back in one call: 19,752 B in three blocks for a save, 23,900 B in four
  for a compaction. The boot's scan carves, at its first piece and only
  in a pass where Auto DJ's join isn't Working and no library update is
  asked, its ranges' block (1,284 B with MARK's 16 rows and no ACKS row
  above them, 3,076 B at most) and, past 40 records, overflow chunks of
  16,384 B (819 records each, at most 16, in one arena of 262,080 B for
  a full never-synced log; chunk by chunk when PSRAM has no block for
  it), all at the top of PSRAM's largest free block through Auto DJ's
  spacers keeping 64 KB free with the block carved, the free block left
  above each closed by caps found by a heap walk (LISTENING-STATS 5.14's
  fix A: a carve made meanwhile, the first frame's canvas or a queue,
  would otherwise land there and split the largest free block for the
  session; the caps are given back, and the arena, when the largest free
  block wouldn't then take the Opus's buffers: the ranges' block asks
  that at every take, since no start is held while it alone is, and the
  arena and its chunks while a track plays, its next track's decoder
  opening in the hold, never held), and gives them back at the fold's
  end, bottom-up (the arena once the boot's save lands, or after its
  fourth try; the ranges' block waits for it).
  Only a fold past the 40 records holds chunks (the scan's pieces reserve
  no look-ahead, `statsglue::kReserveAhead`: the fold carves one at the
  41st record), a full log's, once a card; a card that goes away mid-scan
  gives them back (the fold ends as a partial scan's). While the scan's
  blocks are held an update asked
  waits in Asked (`LibraryUpdate::Wait::Stats`) and Auto DJ's join
  doesn't begin; while chunks are held a track's start waits. In Auto
  DJ's heap model (test_autodj_join, MODELLED, the firmware's own glue on
  a card in memory, nothing of it resident in the model's PSRAM) the
  stats fail none of the 65 update steps the control passes with the
  device's decoder requests, and where no stats block is live when a
  decoder opens their figures are main's to the byte
  (`test_the_listening_stats_across_updates`; a start let through under a
  full log's overflow beside the ranges' block at its largest costs the
  boot's join 65,536 B: the start's wait is load-bearing), and join the
  control's 360,436 B after two updates in every shape
  (`test_the_listening_stats_in_a_model_heap`). The rework's device
  re-run (2026-11-17), with the object in PSRAM, matched main's figures
  but after a library update made while a FLAC played: its 3.2 KB moved
  Auto DJ's kept block out of its hole (106,484 B against 188,404 B),
  which is why it moved; moved, the same sequence gave main's 188,404 B.
  As first built
  (2026-11-11) the stats held HOUR, DAYS, MARK and RCNT's and TRKD's
  chunks in PSRAM (62-195 KB) and gave them back during each update;
  S1's device round 2 found the carves again after each update cost the
  largest free block up to 106,496 B against main, and the owner chose
  the rework (2026-11-12).

  S2 (the lists, the map: LISTENING-STATS.md 6, 9.6; console only) keeps
  nothing between asks (the owner's "A: nothing held", 2026-11-20). Each
  console ask (`app/StatsLists`: Hr, Hl, Hw, Hp; one at a time) waits for
  the stats on and the boot's scan done, no library update asked, Auto
  DJ's join neither working nor due and the card worker's walk and
  compactions done (a rank, which comes after them), the card there;
  then, at a
  pass the play log's write gate lets through (the turn Hs and the looks
  take), carves ONE block at the top of PSRAM's largest free block
  through the boot hold's TopHold (the free block above it closed by
  caps; a decoder's room asked, the ask refused without it), holding the
  ask's state and everything its steps fill (the rank's work memory, the
  lists, the 30 days' RCNT rows, a copy of the records, and for Hl or Hw
  the played set, the folders' states, the album bits, the lists'
  hashes). At the hand-off (the worker free, on the loop) it copies the
  records and opens `stats.bin` and its base (the worker allocates
  nothing); a step the worker hasn't taken in 30 s is given up. The card
  worker then ranks (`ScanScheduler::
  Job::Stats` in the Rank lane: background work after a compaction,
  never under the update step or a yield, priority 0 lit and 1 dark,
  never cut; `lib/core/StatsRank`: the base, `stats.bin`'s TRKD and the
  records merged by hash, RCNT summed by hash, each list its cap and 16)
  or reads a track's rows (Hp, the Track lane beside the waveform read:
  a binary search of the base, no sparse index kept). While its step
  runs, no stats save and no slot is made (`PlayHistory::loop`),
  so nothing replaces `stats.bin` under its reads. Hl and Hw then walk the
  library on the loop after Auto DJ's step (`lib/core/StatsMap` over
  `pathhash::Walk`, up to 8 ms a pass, never in a pass the join works,
  the loop's idle wait short meanwhile; an index that changes under it
  begins it again). The block is given back when the ask ends; while it is
  held a library update waits in Asked (`UpdateEnv::statsWait`, as for the
  boot scan's blocks), Auto DJ's join doesn't begin, and a remount's boot
  scan waits a pass at a time. `.bss` holds the ask's few bytes of state
  (`ListeningStats::lists_`); its PSRAM comes and goes with it. The walk
  keeps nothing Auto DJ's join keeps, so the join's object (824 B, in
  Auto DJ's PSRAM from setup) is main's size.

  S3a (the stats pages' asks: LISTENING-STATS.md 9.7, under "A: nothing
  held"; the stats pages make them since S3b, below) shares S2's one slot. A
  page's ask (`StatsLists::ask()`, forwarded by `PlayHistory::statsAsk()`
  for S3b's `UiHost`) is a visit's (every list, the 7 days and Not played
  yet) or Not played yet's lean ask, and only the listener's navigation
  makes one; with the card away or held it is dropped at once (No card).
  In Asked it holds nothing and waits for S2's gates, for the card
  worker's tag scan while it holds its memory (its work memory and any
  View in it, 90-124 KB of PSRAM no other gate counts:
  `CardJobs::scanHeld()`, which `CardTasks` hands over each pass as
  `restAhead()` by `statsvisit::restHolds()`, leaving out memory no
  step will give back, `scanStuck()`, and the battery floor's pause:
  memory carved mid-rest stays held there with no step to give it
  back, so a visit goes ahead, its take's decoder-room check guarding
  playback; the owner's "Only while held", 2026-11-21, and "Don't
  wait at the floor", 2026-11-22; S2's asks don't wait for it) and
  for the Rank lane's own waits (a lit list moving, input in the last
  0.5 s, the ring, an underrun, a long decode
  pass, a track change, a seek, Bluetooth: `ScanScheduler::yieldNow()`,
  which `CardTasks` hands over as it hands `workerAhead()`, and the
  pass's own input), so no block is taken while one holds; the pages'
  phase (`statsvisit::phaseOf()`, pure) reads Working, then Waiting from
  3 s. (The tag scan's wait stops a take only: a scan whose first carve
  comes during a visit's hold carves beside it.) At its turn a visit
  first borrows its **snapshot** (`lib/core/StatsVisit`: 3,860 B on the
  spare's 1,706 albums, at most 4,096 B; byte-packed, a 160 B header
  with the key, the totals, the 7 days and DAYS' span, each list's rows
  with u16 track ids, Not played yet's album bits and their A-Z
  directory). Nothing is carved for it: it is lent the Dance tab's
  tracker scratch, 4,096 B of PSRAM that `DanceMode` carves at the boot
  and keeps, idle while that tab is down (`DanceMode::lendScratch()`,
  `statsvisit::loanOk()`, through main.cpp's `statshold::borrow()`; the
  owner's "Borrow Dance's block", 2026-11-21: the stats own no memory).
  The loan is refused while the Dance tab is up (shown and lit), past
  18,432 albums, or with no block made at the boot: No room. The
  snapshot is held after the ask while a stats page shows, served
  (`snapshot()`) only once its ask has landed. Then the grades are tried
  in order through S2's hold, each one block whose dead regions are
  reused (`statsvisit::layout()`, the one arithmetic for the firmware,
  the console and the heap model; its head is `sizeof(StatsLists::Ask)`,
  1,600 B, held to `statsvisit::kAskHeadBytes` by a `static_assert`):
  Full (the lists and a u40 played set, each played hash's top 40 bits)
  130,800 B on the spare, else Lists 81,472 B; Not played yet's Lean
  122,448 B, else No folders 109,856 B. Every grade refused releases the
  snapshot the ask borrowed (No room). The card worker ranks (DAYS, then
  RCNT, then the tracks; the lean ask's rank reads the tracks alone,
  into the u40 set); at `finishRank()` the loop seals the wanted set (a
  heap sort) and copies every kept row into the snapshot
  (`statsvisit::write()`), then walks the library for the lists' ids
  and, over the u40 set, the album bits (lit, 100 tracks a slice, 4 ms a
  pass, none in a pass with input; dark, S2's), and in the walk's last
  pass `resolve()` and `notPlayed()` write the track ids and the album
  bits into the snapshot, the block given back in that pass. A take's
  hold is bounded: a wait before the hand-off, the walk held 1 s, or the
  card worker taking no step of it in 30 s gives the block back, the ask
  back in Asked, no count (after the 30 s give-up it is held there 30 s
  more, holding nothing: `statsvisit::stallHolds()`); each take's
  figures are a `[listen]` line, landed or not. The lit cap (`kLitCap`,
  on: the device's run 3a-1 found lit visits past 3 s, and the owner
  chose "Cap on"; `Hc0`/`Hc1` switch it for the session): a visit's rank
  at priority 1 and its walk at the dark's pace, lit or not, and its
  block given back once its holds reach 3 s in all (Capped, nothing
  asked by itself). The snapshot is released (the pointer dropped,
  nothing freed), a `[listen]` line each, by `release()` (S3b's `Ui`:
  the pages left, another tab, the dark, a suspend for another screen
  such as the input lab, the clock set over an undated snapshot
  (`Ui::statsUndated()`), `uil<n>`, a new index (a Live or a rebuild:
  `Ui::libraryChanged()`) and a made-up view's write, `uiSx1`-`uiSx9`),
  when the Dance tab comes up
  (`DanceMode::setActive(true)` calls `dancelend::reclaim()` before its
  tracker reads into the block; an ask in flight then ends without
  writing, and nothing asks again by itself), at the library update's
  fence (`StatsLists::drop()`: no heap bytes, so none in the fence's
  `[lib]` line or the memory check's `alsoFreed`), at the orderly end
  (`PlayHistory::flush()`, plays pending or not), with the card away or
  held and with the stats off, and when the library's index is no
  longer its key (a remount: `StatsLists::loop()`, each pass). A held
  snapshot holds neither Auto DJ's join nor a library update:
  `listsHold()` is the ask's block alone. The console's twins: `Hv`
  (`Hv1` Lists forced) and `Hn` (`Hn1` without the folders' states) ask
  as a page does (`Hn` needs no snapshot and runs with the Dance tab up;
  `Hv`, `Hv1` and `Hu` are refused then), `Hu` holds a visit's snapshot
  as a page would until `Hu0` (the Dance tab coming up releases it, not
  asked again; the fence releases it and asks again after the Live),
  `Hk` prints the held snapshot, paced by the serial port's room, and
  `Hc0`, `Hc1`, `Hc` the cap. `.bss` is 16 B over main's (`StatsLists`
  24 to 44 B); `DanceMode`, `ui::Ui`, `CardTasks` and Auto DJ's object
  are main's sizes (`ui::Ui` held at 9,416 B by a `static_assert` since
  S3b; 9,520 B since the pages' untangling, 9,584 B since `StatsPage`,
  9,608 B since the list's row source in parts, 9,560 B since the A-Z
  rail's three buttons, 9,568 B since Now Playing's volume keys,
  9,608 B since the Library's search and 9,640 B since the equalizer's
  page, which the playlists' step 2a kept: the UI
  section's "The pages' objects"). S3a first
  carved the snapshot as a plain block, and the device's run 3a-4
  (2026-11-21) found that, held, it moved main's
  PSRAM (free 3,908 B under, the largest free block 24,576-90,112 B
  under from the second library update on), where the visits alone,
  nothing held, were main's to the byte. The loan carves nothing, so
  PSRAM is main's by construction: the heap model's borrowed way gives
  the visits alone's figures in every history (MODELLED), and 3a-4's
  re-run against main (2026-11-22, V10b's image) found it so on the
  device: every `D`, join and fence main's to the byte, free included
  (MEASURED; LISTENING-STATS.md 9.7, "S3a: V8-V10's device pass").

  S3b (the stats pages' screens: LISTENING-STATS.md 7, and 9.7's "As
  built (S3b)"; 2026-11-24: built on main 37ed055 and host-gated, not
  merged, not yet on a device, its runs 3b-1 to 3b-9 owed) puts the
  pages on the screen: the Artists root's entry row, the hub, the five
  shelves and Last 7 days, all `LibraryPage`'s (`src/ui/LibraryStats.cpp`;
  PageKinds `StatsHub`, `StatsShelf`, `StatsWeek`; since 2026-11-29 the
  three kinds are a page object of their own, `StatsPage`,
  `src/ui/StatsPage.cpp`, and the entry row alone is `LibraryPage`'s: the
  UI section's "The pages' objects"), their looks and words
  lib/core's (`statsview`, `statstext`; test_ui_stats). The `Ui` keeps
  the **held condition**, `statsview::onStatsPages(nav, dark, suspended,
  synthetic)`: the Library tab shown with a stats page in its stack (an
  album, an artist, a bar or a sheet above one counts), the screen lit,
  the UI not suspended, and the card's library (not `uil<n>`'s). The
  snapshot is held exactly while it is true. Its rise comes after the old
  page's `leave()` and before the stats page's `enter()` (at a wake,
  before `redrawAll()`): it folds every shelf's open bar in the Library's
  stack first (`statsview::foldShelfBars()`, the place kept), then asks a
  visit, so the page's first frame reads Working. It asks nothing with
  the stats off, the card out or nothing played; with the card out it
  marks the `Ui` (`statsCardOut_`), so the pages read No card and, the
  card back, offer Try again ("The card is back") with nothing asked by
  itself. Its fall releases after the stats page's `leave()`, so the
  page's place is saved with its rows. `Ui::loop` reads the stats' news
  once a pass, after `host_.snapshot()` and before the dark's return and
  the modal check (S3a's own releases run before it, in
  `PlayHistory::loop`): a release under a shelf that drew the snapshot's
  rows closes what reads them (its sheet, the jump grid) and enters it
  again at 0 rows; the hub and Week follow in place. The pages keep no
  pointer into the snapshot: each draw and act reads it again through
  `UiHost`'s nine stats calls (`statsAsk`, `statsCancel`,
  `statsRelease`, `statsPhase`, `statsNews`, `statsSnapshot`,
  `statsSetWindow`, `statsLifetime`, `statsMadeUp`), checked against its
  key and the index's tracks, and a shelf's act hands the queue an id
  view over its rows (above). A stats page latches its counting days at
  its `enter()` and at the wake, and holds them to the next
  (`statsview::latchDays()`, LISTENING-STATS.md 7.10), so a new UTC day
  never moves the hub's rows or the tray under the finger. The console's
  made-up views (`uiSx1`-`uiSx9`, look only: the UI's console `ui`,
  below) write theirs into the same Dance block (views 1, 3 and 4), carving
  nothing. `ui::Ui` stayed main's 9,416 B to the byte for it (the owner's
  "Byte-exact", 2026-11-22; a `static_assert`, which holds its size still:
  the UI section's "The pages' objects"): its three new bytes, the
  held condition, the card-out mark and the made-up view (RAM only), sit
  in its padding. `LibraryPage` stays 836 B (the entry row's latch, the
  minute, the drawn shape and texts and the counting days held are in its
  holes; gdb; 608 B, and `StatsPage` 68 B with those four, since the
  stats' pages are their own object), and `ListView` 432 B (408 B since
  the A-Z rail's three buttons) and `ListLayout` 12 B (each a
  `static_assert`).
  `.iram0.text`, `.dram0.data` and `.dram0.bss` are main's (`StatsLists`
  44 B); flash grows by 35,888 B of `.flash.text` and 26,376 B of
  `.flash.rodata` over main 37ed055, the strings and their nine
  translations among it: 75 % of the 6 MB slot by flash_guard's count
  (74 % at main; MEASURED, the host builds and gdb).

## Input

One input layer (`ui/Input`) reads the touch panel (the glass and the
button strip below it); every screen gets **events** from it and nothing
else reads the hardware
(the input lab, a measuring tool, is the one exception: while it is open the
layer is suspended).

- **Touch correction** (`TouchCalibration`, host-tested). Every touch
  point goes through a monotonic piecewise-linear table per axis (x knots
  every 40 px, y every 60) before anything hit tests it. **The default is
  no correction** (identity): panels differ, and a stranger's Core2 must
  not get a table fitted to one unit's panel. The one panel measured, the
  user's, reads x too far right, more so further right: ~0 at x 60-150,
  ~+20 px at x 190, +35-45 px from x 240, and it stops at 319 (thumb and
  index finger alike: the sensor); y reads true. Its table, the
  least-squares fit (smoothed, slopes kept between 0.25 and 4) of the input
  lab's 72 target-practice taps, is kept as `TouchCalibration::labFitX()`:
  the host tests fit the same logs and check it still matches, and use its
  inverse (`Axis::unmap()`) as a skewed panel. A reading clamped at 319
  can't say how far out the finger was (the lab table puts it at ~282). So
  **a control at the right edge must have a hit area that reaches the
  screen's edge and is at least ~40 px wide**, and **two controls side by
  side on the right half need their split well right of the left one's
  centre**: uncorrected, the lab's panel reads a tap on View's centre in
  the toast (x 214) at 242, and one on the speaker card's volume chip (242)
  at 269. `test_ui_library` audits those pairs (the toast's View / Undo,
  the sleep toast's +10 min / Turn off, the tabs, the speaker chip / radio)
  against the lab panel and a true one. (The jump grid's 44 px cells can't
  be: uncorrected, a right-half letter lands one cell right; that is what
  calibrating is for.) Events also flag a clamped reading
  (`InputEvent::atRightEdge()`, `inRightEdgeZone(left)`). A table is saved
  in NVS (namespace `input`, key `cal`), checked by a checksum when loaded;
  without it, no correction.
- **The touch check and calibration** (`ui/CalibrationScreen`, the rules
  in `TouchCheck`, host-tested; texts and rooms in `UiText`). One screen,
  made in PSRAM on first use, that owns the display while up (main.cpp
  suspends the UI and the dancer; the screen stays lit, and the idle
  power-off waits for it), drawn with the UI's fonts, colours and the
  Output accent. Every button is a **full-width 40 px row hit tested by y
  alone** (the panel reads y true), the glass's way out is a pill at the
  top **left** (x < 110: a panel that reads right carries taps away from
  it), and the strip's **A click is the way out on every page** (Skip, Not
  now, Cancel, Discard, Done; Undo right after a Save), with a red arrow
  and "A: Cancel" over the A dot. That is the one exception to
  `ButtonPolicy`'s "the same on every screen": main.cpp routes A's click
  to the screen only while it is up (A's hold and all of B and C stay the
  policy's). A touch that went down before a page or cross was drawn, or
  within 300 ms of it, is ignored (a bounce is never the next cross's
  sample), and after 60 s with no touch it closes as its way out (nothing
  saved, and the first-boot check not answered). It opens four ways:
  - **The first-boot check**: with no table saved and NVS `input`/`cal_ask`
    unset (`TouchCheck::due()`), before the UI starts (so before the tips).
    Three dots, one at a time, at x 50, 190 and 280 (where the lab's panel
    was 0, +20 and +40 px off), each tap leaving a mark; one more than 90 px
    off is asked again, once. The verdict (`TouchCheck::verdict()`):
    calibrate when a dot is more than 30 px off, two of three more than
    15, or a dot away from the edges read the clamp; it says which way
    ("Taps land about 40 px to the right of your finger"), with
    [Calibrate] [Not now]; else "Touch is accurate", a tap goes on. Only
    an answer stores `cal_ask` (`TouchCheck::answers()`): Skip, Not now,
    Calibrate, going on from "Touch is accurate" (A for any of them), or a
    calibration tapped through to its result, however it was opened. The
    60 s close doesn't (nor a Cancel on the crosses, or `aq`): a Core2
    switched on and put down for a minute asks again at its next boot,
    until someone answers. **The user's own unit
    has no saved table and no `cal_ask`, so it shows the check at its next
    boot**: that is the intended first device test, not a regression.
  - **Output > Touch calibration** (its line: "Not calibrated" /
    "Calibrated on this Core2"): a sheet with Calibrate, Test taps,
    and Remove calibration (red, while a table is saved; a dialog asks).
  - **The rescue**: while the start-up screen shows (the UI not started,
    glass events going nowhere), a finger held anywhere on the glass for
    2 s opens the crosses, and the UI's start waits while that finger is
    down. The screen's last line says so, and it stays at least 1.5 s after
    that line shows (setup() can outlast the screen's 3 s). It needs no accuracy, and a glass hold has no other meaning
    there (a B hold would switch the output at 500 ms). The finger goes on
    once the screen lights: the FT6336U likely takes its baseline at power
    up (still to check on the device).
  - The console: `a` (`a5`-`a9`), `ac`, `ab` (`ab0` forgets `cal_ask`).
    With the screen off (or the glance), these wake it and the screen
    opens once the panel is awake, the whole UI drawn: nothing may be
    drawn into a sleeping panel (below).

  The crosses (`TouchCheck::kCross`: 9, distinct x and y each; no cross's
  sample window reaches the Cancel pill, and none is drawn in the A
  hint's corner): a tap within 70 px (x) and 50 (y) of the cross, from the
  raw reading, is a sample (a tick and a green flash); a miss buzzes (the
  inert double buzz) and asks again (a retap counts after 150 ms, not the
  page's 300: only a bounce of the miss is ignored), and after two misses
  a third tap within 20 px of the last is taken, up to 120 px from the
  cross (two taps that agree are the panel's reading, not the finger's).
  The glass's two ways out are judged first: the header's Cancel, and the
  "A: Cancel" label over the A dot (x < 200, y >= 222, at least 22 px
  below every cross; on the other pages that band alone is the A label,
  as the A click). Then the fit (as above) and the result: "Now: up to 42
  px off, average 21" (the table in use) / "Calibrated: up to 12 px off,
  average 6" (2D distances), with [Save] [Try again] [Discard]. The new
  table's figures are leave-one-out (`TouchCheck::measureUnseen()`: each
  tap against a table fitted to the others, 2n+2 small fits): measured on
  the taps it was fitted to, 9 x knots follow 9 taps' finger scatter, and
  a panel that reads true was told to save a table worse than none (a
  simulation of a true panel with 5 px of scatter per axis: "better" in
  44% of runs). **A reading at the panel's clamp on a skewed panel is the
  exception**: on that axis it is judged on the table fitted to all the
  taps. Every finger past the clamp reads the same, so the other taps
  can't predict it: left out, the table's end was extrapolated from the
  taps inside, which the saved table never does (it puts the clamp where
  the taps that read it were aimed). On the lab's panel the crosses at x
  20 and 300 read 0 and 319, and they set the "up to" figure (up to 15-23
  px in the host simulation, 15-20 on the device, against 27-35 with no
  table): it undersold a good fit. With the rule it reads up to 8-14
  (average 5-8), and it is still never better than the table on its own
  taps. Skewed: on the taps inside the clamps, leave-one-out beats the
  table in use by 3 px on average. A panel that reads true reads the
  clamps too when an edge cross is tapped 20 px towards the bezel, and
  judged on the fit those two taps flattered its table into "better" (37
  of 588 simulated runs with both edge crosses so); its taps inside show
  nothing to gain, so there, as on a panel already corrected by its
  table, the figures stay plain leave-one-out (`test_touch_input` checks
  them against it). `TouchCheck::outcome()` judges the figure shown
  against the one with the table in use: Save first only when the new
  table is at least 3 px closer on average (the same simulation, before
  the clamp rule: 0.1% of runs on a true panel, 95% on the lab's); else
  Discard first, "already accurate" when the taps average within 8 px
  with the table in use, "no better" otherwise: a table fitted to finger
  scatter helps nothing. A fit whose rms is over 15 px on either axis is
  "the taps didn't agree", with Try again first. After Save the check page
  (a coral ring where the Core2 reads each tap, a grey dot where it would
  without the table; its key, a grey dot and "without calibration", in
  the A hint's band), where A undoes the Save (the table before is kept in
  RAM). Its two lines of instructions go at the first tap: the marks draw
  anywhere from the top of the screen (the header too) to the Done bar,
  never under or over the instructions, so a tap near the top shows where
  it landed like any other (they drew over the lines before, and a tap on
  the header showed nothing). After 16 taps the marks clear, the header is
  drawn again, and it goes on.
- **The scripted finger on a skewed panel** (console `uk1`, `uk2` with up
  to 4 px of deterministic jitter a touch, `uk0` off): the scripted finger
  (`uit`, `uih`...) then reads x as the lab's panel did (its table's
  inverse, clamped, the edge flags from that), and the table in use
  corrects it as a real touch's, so a run can take the check, the crosses,
  the fit, the Save and the check page end to end and see the fit recover
  roughly the lab table (`test_touch_input` does the same on the host).
- **Checked on the device** (2026-09-30, the user's Core2, scripted finger
  only: no hand, so the FT6336U's behaviour with a finger already down at
  power-up is still open):
  - Boot with nothing saved: "[input] touch: no correction (default), the
    touch check is due", and the check opened ~1.4 s after the console line.
  - The check with `uk1`: the dots read 2, 21 and 37 px off, "Taps land
    about 35 px to the right of your finger. Calibrate now?"; Calibrate
    opens the crosses. With `uk0` (an exact finger): "Touch is accurate",
    a tap goes on.
  - The crosses with `uk2`: progress "n of 9", a miss (a tap 140 px away)
    buzzes and shows "Missed: tap the cross itself", then a tap on the
    cross counts. Cancel by the top-left pill, by the strip's A (from
    Output's sheet, back to the same scrolled Output list), Discard, Try
    again, Save, the test taps page (rings, grey uncorrected dots), Done by
    its bar and by A, A's Undo right after a Save ("Undone", no correction
    again), and a deliberately scattered run: "The taps didn't agree".
  - Four fits of 9 jittered taps: "better", now up to 27-34 px off
    (average 15-16), the new table up to 15-20 (average 7-10) on taps it
    wasn't fitted to, 4-7 on its own. The leave-one-out took 393 ms on the
    loop task. One saved table: x 40->45.0, 80->78.5, 120->117.2,
    160->151.1, 200->181.7, 240->215.1, 280->254.5 (the lab's: 43.2, 78.5,
    122.7, 154.4, 181.9, 212.3, 253.1); the ends differ (0->17.8, 319->297.9
    against 25.6 and 281.3) because the crosses at x 20 and 300 read at the
    clamps. The unseen "up to" figure is set by those two edge crosses
    (left out, the edge is extrapolated), so it reads worse than the saved
    table does at the edges. (Fixed since: on a skewed panel, clamped
    readings are judged on the fit, above; rechecked below.)
  - Output: the row reads "Not calibrated" / "Calibrated on this Core2";
    the sheet shows Remove calibration only when calibrated; its dialog's
    Cancel keeps the table, Remove takes it off with a "Calibration
    removed" toast.
  - The rescue: a glass hold at boot opened the crosses at 2.0 s with the
    UI waiting; A left them and the UI started. A strip B hold in the same
    window switched the output (to Bluetooth) and did not open them; a B
    hold after start switched it back.
  - The screen stayed lit with the check up and untouched, which closed
    itself at 60 s; then the usual dim (20 s) and off (30 s).
  - The user then calibrated with a real finger: it worked well. Three
    follow-ups, rechecked on the device (scripted finger, the user's own
    table in use): `ab` left untouched closed at 60 s with "the touch
    check isn't answered", and `as` no longer said "answered"; opened
    again, Skip stored it. Four `uk2` runs of 9 crosses: "better", now up
    to 14-19 px off (average 10, the user's table on the lab's skew), the
    new table up to 9-13 (average 5-7) on taps it wasn't fitted to, 5-8
    on its own, the leave-one-out 435-486 ms (against 15-20 by plain
    leave-one-out in the run above). The test taps page lost its two lines at the first tap; rings and
    grey dots then showed near the top (one on the header, clipped at the
    screen's edge), and the 17th tap cleared the marks with the header
    drawn again. The "without calibration" key sits in the A band.
  - Two bugs found and fixed. (1) Opened while the screen was off (the
    console), the screen drew into the sleeping panel (Ui::suspend() lets
    the screen that takes over draw at once): its last piece, the A hint,
    came out shifted ~118 px, in the wrong colours. Now it wakes the screen
    and opens once the panel is awake. (2) A B click refused by the pocket
    rule while the calibration was up drew the UI's "Tap the screen first,
    then B plays" toast over it: `Ui::warn()` and `Ui::toast()` drew while
    the UI was suspended (`note()` already didn't). Both now log and skip.
  - Not wired, by design: B isn't Done on the check page (A and the Done
    bar are), and a B click while the calibration is up plays or pauses as
    ever.
- **The glass** (`TouchRecognizer`, host-tested): Down, Tap (within 12 px
  and 500 ms; its position is where the finger landed), LongPress (500 ms,
  while still down), Release, DragStart / DragMove / DragEnd, and Fling.
  The release velocity (over the last 60 ms) is **capped at 2,000 px/s**,
  and `KineticScroll` caps flings at the same speed: faster, nearly every
  frame of the hardware scroll moves more than its 84-line step and becomes
  a full redraw. A touch that lands on the button strip (raw y >= 240) is
  the buttons' and makes no glass events, unless it is a swipe up from the
  strip (below); so is one that lands on a key a page drew over A or C
  (Now Playing's volume keys, below). **A finger that lands on a moving
  list takes hold
  of it** (2026-11-27, `TouchRecognizer::grab()`, which `ListView` asks for
  at the
  Down that stops a fling or a snap; test_touch_input): the owner saw a lag
  between a quick scroll up and a quick scroll down. That press can't be a
  tap on a row, yet it had to cross the tap's 12 px before it was a drag,
  the list standing still under it, then jumping the 13. Now it is a drag
  once it moves more than 2 px (a smear), and it never becomes a long press:
  a finger that rests on the list it stopped, then slides, still scrolls it
  (before, the long press at 500 ms took the rest of that touch). Lifted
  where it landed it is a Tap as ever, the list's stop. The list counts as
  moving from that Down, so the A-Z rail or the scroll bar no longer comes
  up under the finger and goes again as it moves off (a column pushed, then
  filled, in the turn). Host-tested, and on the owner's Core2 the same day
  (v0.15.0's code with this, its 19,671-track card, nothing playing): the
  scripted finger set down on a flinging Artists list for 0.8 s
  (`uis160,220,160,90,60`, then `uih160,120`) logged its `[touch] down` and
  its `[touch] tap` with no `[touch] long press` between them; a catch and
  a pull back (`uid160,100,160,180,300`) drew 51 frames at 52.8 a second,
  6.2 ms at most; and the owner, by hand: "The scrolling is a lot
  smoother." Left as it was then: the row the turn brings back was still
  rendered in its first frame (the six row sprites hold no row behind a fast
  fling), and no row is rendered ahead while the finger rests (which way it
  goes is the finger's). The list now gets that row back while the finger
  holds it (UI, "A list a finger caught gets its row back").
- **The button strip** (`StripButtons`, host-tested). The three buttons
  are made from the same touch point as the glass, not taken from
  M5Unified's BtnA/B/C: those press for any point in the strip that isn't
  "moving", and once one is down a sliding finger adds its neighbours. So
  a flick up the Queue that ended in the strip, where the panel lost the
  finger and found it again as a new touch, clicked B and C at once (a
  "random pause" and a skip, in the device log). Now **only a touch that
  went down in the strip presses a button**: the one under where it went
  down (raw x 0-106 A, 107-213 B, 214-319 C, M5Unified's split), however
  it drifts after. Moving more than 20 px from there cancels it (no click,
  no hold, the repeats stop: `ButtonGesture::cancel()`). **A key drawn
  over a button presses it** (2026-11-30, `Input::setKeyRows()`,
  test_touch_input): Now Playing draws a − and a + over A and C in the
  screen's last 22 rows, and the owner's taps went to them. In a first
  session of rapid taps 48 of 154 landed there (raw y 222-239, median 233,
  the glyphs' row; the strip begins 7 px lower) and did nothing, and in
  the session after it four good presses of A in a row were thrown away
  as bounces of such a tap (the windows below open again after each
  ignored touch, and the finger was back within 150 ms every time). So
  while those keys show, a touch that lands on their rows over A or C
  (the corrected y from 218, where they are drawn; the panel's x in A's
  or C's third; raw y under 240) is that button's press, as if it had
  landed on the strip under it: the same click, hold and repeats, the
  same 20 px of slop, the same bounce windows, and no glass event
  (`TouchRecognizer::Sample::key`, the `key` of
  `StripButtons::update()`). Its landing still counts as a touch on the
  glass for the pocket rule (below), as those rows' did before: the
  listener is looking at the screen. Sliding up off the keys is the swipe from
  the strip. Over B those rows stay the glass's, where nothing takes a
  touch; and there are no such rows under a sheet or a dialog, on the
  glance, with the screen off or another screen up, or on any other page
  (`Ui::loop()` says so each pass: `pageShowing() && volumeOnPage()`).
  With it the owner's next session was 110 presses, 48 of them on the
  keys, all acted on and none ignored; one tap a row above the keys
  (y 217) was still the transport's, and opened the playback menu.
  **A swipe up from
  the strip scrolls**: if that move is upward (at least as much up as
  sideways, or onto the glass by then) the touch is handed to the glass
  recogniser as a drag (`TouchRecognizer::fromStrip()`): a DragStart at the
  hand-over point with no Down before it (so the list moves with the finger
  from there, no jump), then DragMove, DragEnd and Fling (capped) as any
  drag, each flagged `InputEvent::fromStrip`; never a Tap or a LongPress,
  and no tick. The Ui gives it to the page (nobody's under a modal: the
  sheets, dialogs and the volume slider only have presses), and only the
  lists follow it (`ListView`, the Library, Queue and Output pages; the
  Queue's edit bar and the A-Z rail's buttons are not pressed); Now Playing ignores
  it. A slide along the strip, or down it, stays ignored, and one that
  later turns up onto the glass becomes a swipe there; a press that has
  held (500 ms) did its hold and never scrolls. A touch that went
  down on the glass never presses one, wherever it goes; a strip touch
  starting soon after a touch that wasn't a press lifted (a glass touch,
  or a strip touch already ignored) is ignored as the panel finding that
  finger again: within 150 ms anywhere, and within 400 ms if that touch
  had moved (a swipe) and this one is within 60 px of where it was last
  seen. (The captured finger came back within ~145 ms; one found a little
  later, sliding less than the 20 px slop into C, would otherwise click B.
  A deliberate press elsewhere, or after another press, is not held up.)
  Such a touch presses nothing, but a swipe up from it still scrolls
  (flicking the list again and again from the strip is quicker than the
  windows); a swipe from the strip, once lifted, opens them like a glass
  touch.
  Only the panel's first touch point counts, as for the glass: a second
  finger pressing the strip does nothing, and when the first point
  becomes another finger without a lift (the first lifted, a second
  stayed on) the old touch lifts and the new one goes down there, bounce
  rules and all. Each rejected strip touch logs
  `[button] ignored: <button> at x,y (raw): <why>` once (a second finger
  too), and a swipe handed over `[button] B at x,y (raw): a swipe from the
  strip (n px): scrolling` (its fling logs `[touch] fling ... from the
  strip`). The user's
  measured presses (down at y 247-278, clicks 17-143 ms, holds
  509-2383 ms) all still count (the host test replays them).
- **The buttons** (`ButtonGesture`, `ButtonPolicy`, host-tested): Click,
  Hold at **500 ms** (the user's clicks lasted 17-143 ms, holds 509-2383 ms),
  Repeat every 200 ms for A and C, HoldEnd. The same on every screen (but
  A's click while the touch calibration is up: its way out, above; and
  B's click on Now Playing, at the end of this item): A
  click volume -5 % / hold the same, repeating; B click play/pause / hold
  switch the output, and switching **to the speaker always pauses first**;
  C click volume +5 % / hold the same, repeating (A and C clicked previous
  and next until the volume design's E1, 2026-11-29: Now Playing's
  transport and the headphones skip now, and Now Playing labels A and C at
  its bottom edge). Each volume step and each B hold leaves a `Feedback`
  (the new volume, or the new output and whether it paused) for the
  screens' HUD (not over Now Playing's volume keys, which show it). The
  glass taps near the bottom edge never fired a button in the user's
  tests, so there is no dead band.
  **B's click is off on Now Playing** (2026-11-30, the owner's call;
  `ButtonPolicy::Transport::clickOff()`, which main.cpp's
  `ButtonTransport` answers from `Ui::onNowPlaying()`; test_touch_input).
  While Now Playing is the page, a sheet or a dialog over it or not, a B
  click does nothing, playing or paused, but the inert buzz and
  `[button] B click: nothing on Now Playing (...)`, with no note: the
  page's own play button is right above B, with the volume's − and + on
  both sides of it. B's hold still switches the output there, and A and
  C are the volume. So the blind pause (PWR, then B: the pocket rule,
  below) is every screen's but Now Playing's, where it takes the play
  button on the glass or the headphones' key.
- **Haptics**: a tap tick (33 ms at level 235, 3.3 V) on every button click
  and a double tick (2 x 33 ms, 80 ms apart) the moment a button hold is
  recognised, both played by the input layer. On the glass the feedback is
  played by whatever acts on the touch (`tapTick()`, `holdTick()`), so it
  confirms only what did something: a tap on a control, a long press on a
  list row that has a hold (an artist, an album, a Queue row), the search's
  delete key (it clears the query) or an arrow of the A-Z rail. A long press
  on anything else is no hold: its lift, where it pressed, is a tap (the Ui
  converts it). Nothing on scroll frames. The lists' A-Z rail is buttons:
  its taps and a held arrow's pages tick as any tap. (`railTick()`, a tick
  per new letter, was its scrub's until 2026-11-30 and is the scroll lab's
  rail's still, console `w`.) Both can be turned off (`ah0`,
  `ar0`, and the haptics also on the Output tab; NVS keys `haptics`,
  `railtick`). `Haptics` plays patterns from a
  FreeRTOS timer, so a tick lasts its length whatever the loop does.

- **The screen's wake** (`WakeLatch`, host-tested in test_ui_input with the
  recognisers and in test_screen_power; [ENERGY.md](ENERGY.md) item 2). A
  finger that lands while a touch doesn't act (dim, off, the glance, or
  lit by an event nobody has answered yet) does only what the screen
  policy makes of it (`ScreenPower::touch()`: it brightens a dim screen;
  on an off one it does what **Touch when off** says, nothing by
  default, a wake, or the glance; on the glance it shows it 10 s more; it
  answers an event's wake): every event is dropped
  (the path the input lab's suspension takes; the recognisers keep
  following the finger) until no finger has been on the panel for 400 ms
  (`kQuietMs`, StripButtons' swipe bounce window: the panel loses a finger
  and finds it again, and a finger found again after a shorter window
  would be a fresh press of B). So its lift is swallowed too (a button
  clicks on its lift, a tap and a fling are made there), and so is any
  other finger meanwhile: no tap, click, hold, volume repeat, swipe or
  tick. It is a hearing-safety rule: a press of B in a pocket, with the
  speaker as the output, can't start music. Each one logs where it landed
  and what it did (and the button, on the strip): `[screen] wake by touch
  at x,y (raw)`, `[screen] no wake by touch at x,y (raw): touch when off:
  Nothing (swallowed until it lifts)`, `[screen] the glance by touch at
  x,y (raw): off again in 10 s (swallowed until it lifts)`. A finger already
  resting on the panel as the screen dims is taken too (its glass touch
  ends with a Cancel), but isn't a wake. The scripted finger isn't a
  finger for it: it acts in the dark (and lights the screen; from the
  glance its glass touches only open the whole screen, as `Ui::onEvent`
  drops them there, while its strip presses, `uip`, reach `ButtonPolicy`
  as from Off).
- **The pocket rule** (`ScreenPower::unattended()`, `ButtonPolicy::
  Transport::startRefused()`). After any wake from Off or the glance (a
  touch, the PWR key, an event, or something that keeps it lit) nobody
  may be looking (the glance itself is unattended: nothing on it acts):
  until a touch lands on the glass (or the PWR key on a screen kept lit, or
  the console), a B click that would start playing on the speaker does
  nothing but the inert buzz and a note, "Tap the screen first, then B
  plays". (A touch that lands on a key Now Playing drew over A or C is
  such a landing, though it is that button's press and makes no glass
  event: `Input::glassLanded()`. On Now Playing itself B's click is off
  anyway, above.) A pause, A and C, the volume, the B hold (a move to the
  speaker pauses first) and a play on the headphones act as ever. Going
  Off ends it. An event's wake from Off also leaves the first touch only answering
  it (swallowed, as a wake from Off would be), so a pocket's contact can't
  tap the dialog's "Use speaker".

The layer costs ~660 B of internal RAM (an 8-event queue, the tables, the
recognisers); the calibration screen is in PSRAM.

## UI

The tab bar design (the design review's winner, with its grafts and the
user's measurements), built as a framework the screens sit on:
`ui/Ui` owns the display, `ui/TabBar`, `ui/ListView` and `ui/Overlays` are
its widgets, `ui/Thumbs` makes the album covers, `ui/EmptyState` draws the
empty and error states, and the five tabs' pages sit on them, all as the
spec has them with the review's grafts: Now Playing, the Library, the
Queue, Dance and Output (with its Pair and About pages).

- **One owner, on the loop task.** The UI is the only thing that draws
  (while no other screen has taken the display: the touch calibration or a
  spike tool, which suspend it; it redraws everything when they let go; one
  at a time: the calibration closes any spike screen, and a spike command
  closes the calibration, so no two draw at once). It
  runs from `loop()`, not a task of its own: the player, the queue, the
  library index and the input layer all live on the loop task and aren't
  thread-safe, so a UI task would need a lock around each, and its own stack
  in internal RAM (6-8 KB of the ~48 KB left while playing). The loop runs
  below the decoder on core 1 (priority 1 vs 2), so the audio goes first,
  and it sleeps 1-5 ms every pass. The `Ui` object and all its sprites live
  in PSRAM (~365 KB: six 320x42 row sprites, a 320x56 strip, a 320x204 panel
  for sheets and dialogs (the content area: room for a 4-row sheet), the rail); the fonts' glyph tables too.
- **The screen's power** (`ScreenPower`, host-tested; `app/ScreenControl`
  on the device; [ENERGY.md](ENERGY.md) item 2: the screen was ~15 mA of
  the ~116 while streaming). Bright at the chosen brightness (Low 60,
  **Medium 100**, High 160, Max 255), Dim (backlight 30) for the last 10 s
  (from 7 s with 15 s), then Off (the backlight's DCDC3 off and the
  panel's sleep-in) after the chosen time without input: 15 s, **30 s**,
  1, 2 or 5 min, or Never; the same whether playing or not. Input is a
  touch that acts as it lands or moves (a finger resting still stops
  counting after 15 s, `FingerActivity`, so a pocket's pressure can't keep
  it lit). The PWR key's short press (`ScreenPower::powerKey()`) turns a
  lit screen, bright or dim, off at once, a held one too (below; with
  Never it is how the listener turns it off), and wakes an off one (from
  the glance it opens the whole screen). On a
  screen something keeps lit (below) it stays on: the press only counts
  as input, deliberate (it answers a wake from Off nobody has answered,
  else the pocket rule ends), and logs `[screen] the power key: stays on`. A finger on
  the panel as it goes off is taken, as one resting as it dims. A touch
  (glass or strip) on a dim screen only brightens it; on an off one it
  does what **Touch when off** says (`ScreenPower::OffTouch`, the Output
  tab's row, added later at the user's request): **Nothing**, the
  default (no wake and no input: only the PWR key and the events below
  light the screen), **Wake** (it wakes it and does nothing else, as
  every touch did before) or **Track** (the glance, below: the playing
  track for 10 s with nothing to tap; a touch on it, 10 s more). The
  input layer swallows each ("The screen's wake" above). A wake from Off
  by the PWR key or a touch, or from the glance by the PWR key, with no
  input after it goes off again 10 s
  later, without the dim step (the pocket guard; not with Never). What
  needs the listener wakes it with the whole countdown: the headphones
  lost (the dialog), "Couldn't reach", a track that failed (their
  `Ui` calls, `UiHost::wakeScreen()`), USB plugged in or out (AXP192 reg
  0x00, read once a second). Headphone keys, track changes and a link
  coming up don't. It stays lit while the start-up screen shows (the chip
  latches a key press, so one made during the boot, maybe the one that
  powered the board on, can read as a click at the first `M5.update()`),
  the touch calibration or a spike tool has the display, a play waits for the
  headphones, a pairing is under way (`BtSession::pairingUnderWay()`:
  not one whose failure the card still shows), or a computer's visualizer
  session or `@identify` banner is up. While a toast with a countdown is up (the idle
  power-off's warning, the sleep timer's fade while it counts down to the
  pause: `holdLit`) a lit screen
  (bright or dim) goes bright and stays lit until it ends, then counts
  down from there; an off one stays off (it may be night). The Pair
  screen's search holds it the same way (`ScreenControl::Hold`, from
  `Ui::pairSearching()`: from the page's entry or Search again until its
  2 minutes, a device picked, the page closed or the screen off), so the
  listener's taps on the list act and the search isn't stopped by the
  screen going off: on 2026-10-04 the screen dimmed 20 s into it, each tap
  on the dim screen only woke it, and at 81 s it went off and stopped the
  search; pairing took three tries. Logged as `[screen] held lit while the
  Pair screen searches (2 min at most): no dim, no off` and `[screen] the
  Pair screen's search stopped: the countdown again (dims in 19 s)`. One woken
  during it is held from the wake, except that a touch's or PWR's wake
  from Off keeps its pocket guard until input follows (for the idle
  warning that wake is input, which ends the warning); the glance is
  never held, dimmed or kept by Never: 10 s from its last touch, then Off. `ScreenControl` alone switches the backlight, and the
  panel's sleep-in and sleep-out (under `LcdLock`, at least 120 ms apart;
  5 ms after a sleep-out before anything is drawn). Going
  off, the UI goes **dark** first (`Ui::setDark`): every `gfx` fill and
  push is dropped (and the list's and the dancer's own pushes), the loop
  keeps the snapshot, dialogs, toasts and their timers but draws nothing,
  a fling stops, no cover job starts, the dancer stops, and the Pair
  screen stops its scan. Waking, the UI draws everything (the list's
  scroll registers sent again, the tab bar, the page, whatever was open
  over it: a dialog opened in the dark is there) after the sleep-out and
  its 5 ms, with the backlight still off, then the backlight. Nothing is
  drawn into the sleeping panel: on the device, pixels written in
  sleep-in landed garbled in its memory (rows shifted, colours
  byte-swapped) and stayed so until drawn again. The glance
  (`ScreenPower::Level::Glance`) is lit with the UI still dark under it,
  and `ScreenControl::apply()` decides by what the panel and the UI show
  now, never by the level before (one pass can change it twice): from
  Off, the sleep-out, then `onGlance(true)` (`Ui::setGlance()` draws it
  whole), then the backlight; to the whole screen (the PWR key, an
  event, keepLit, the console), the backlight off, `onGlance(false)`,
  `onDark(false)` (the UI drawn again), the backlight; to Off,
  `onGlance(false)`, then the sleep-in. A glance the UI didn't draw
  (refused, or no UI: no PSRAM) keeps the backlight off: the panel's
  memory is stale. Each change logs
  `[screen] <from> -> <to> (<why>)`. The Bluetooth search rests at once
  after its burst while the screen is off (or the glance) and nothing
  plays or waits,
  unless the headphones dropped while listening (`BtSink::setQuiet()`). NVS namespace `screen`: `off_after`, `bright`, `touch_off` (schema 6).
- **Frames.** Only what changed is redrawn (each page keeps what it drew and
  compares the one `AppState` snapshot the host fills per pass). Animation
  is drawn on a **frame clock kept on deadlines** (`FrameClock`: each frame
  due a period after the previous one's deadline, so a late pass doesn't
  push the rest back; after a stall the cadence starts over, no catch-up
  burst), with `ScrollGovernor` as the safety net (fewer frames, or whole
  rows, when the decoder's buffer runs low). **A moving list's frames go by
  the panel's scan** (0.14.0; `ui/PanelScan`, `lib/core/ScanSync`,
  host-tested; [UI-SPIKE.md](UI-SPIKE.md), "Frames on the panel's scan"):
  the Core2 doesn't wire the LCD's TE pin, but the ILI9342C says where its
  scan is (Get_Scanline, 45h: 16 us a read), and the UI times four
  refreshes when it starts (`[ui] panel scan: 244 lines a refresh, 13992 us
  (71.5 Hz), row 0 at line 2: list frames follow it`). A move's bus hold
  then starts in a window of the scan: just behind it at the first row of
  the strip it rewrites (the bus is slower than the scan and stays behind),
  with its address after the scan has left the band and before it is back,
  so the scan never shows the move half done; every refresh may have its
  frame (the clock's period is 10 ms there: it only keeps two frames out of
  one refresh). A list moving by itself is drawn where it will be when the
  frame shows, sleeps to its window and holds the bus at priority 3 (the
  task table, above); a finger's frames poll for the window, so the frame
  has the finger's latest place. A frame the loop comes too late for (a
  decoder pass fell on its window), and the first one after a refresh that
  had none, is drawn at once (a tear over the rows the scan had passed, for
  that refresh; no frame waits out a window it missed). MEASURED on the
  19,533-track card, a fling at the 2,000 px/s cap: 68-69 frames a second
  with nothing playing, none more than 15.5 ms after the one before, the
  address in the band for 4-9 frames of 205 (on the frame clock, `uiv0`:
  2 in 3); with an MP3 playing 54-55 a second, 26-37 ms at the worst, 1 in
  3 in the band (30 a second and a frame of 30-46 ms before 0.14.0). A
  panel that doesn't answer
  (`[ui] panel scan: not readable ...`; an LCD that lost its setup in a
  restart does the same: "The LCD's setup check", above) leaves the list on
  the clock, at 60 frames a second (30 until 0.14.0); so do full redraws, always. (A
  frame drawn before the clock's deadline leaves the cadence where it is:
  `FrameClock::drawn()`; counted, each put the next deadline a period
  further off, as the A-Z rail's thumb did while it was drawn with the
  rows of a scrub's band.) Another page's animation (Now Playing while a finger
  scrubs its seek bar) stays at 30 a second on the clock. Everything is drawn into a PSRAM sprite and pushed in
  pieces of at most 40 lines, each under its own `LcdLock` (`ui/Gfx`).
  **A picture put in place goes whole** (`ui/PanelScan`'s `Whole`,
  `gfx::pushWhole()`; the rule is `ScanSync::rows()`, host-tested): a list
  row drawn again where it shows (a press, a cover that landed, a
  recount's row, `pushOnRow()`'s piece) and, once the page is up, Now
  Playing's seek bar, readout, cover, text and zones. Such a picture used
  to go out when its caller got to it, in those holds of 40 lines, at the
  loop's priority: the scan could come on the line being written (the rows
  above it new, those below old, for a refresh), and a decoder pass could
  cut in (the picture half written for 10 ms and more). Now it is composed
  first; then the scan is read and the hold begins when the scan will not
  come on the written line. A wide picture's line is slower on the bus
  than a scan row (130-140 us against 57): begun just behind the scan,
  done before the scan is back. A narrow one's is quicker: begun clear of
  the part the writing would overtake the scan in. How long a hold takes
  is known between two figures (the wire's 0.4 us a pixel; 7/16 us a
  pixel, 8 us a line and 100 us a hold), and the two limits lean on
  opposite ones, so the window is the one that is clear for both and all
  between. That is two thirds of a refresh for a list row, so the wait is
  nothing most times and 4.6 ms at the worst (5.8 for Now Playing's
  transport strip, the tallest). The loop task then holds the bus for all
  of it at priority 3, as a move does (6 ms for a row, 8 at the most).
  Three cases don't wait. A picture under a list that moves (a fling, a
  drag, the press lifted at a drag's start) is held the same but begun at
  once: the next frame has a window of its own to make. A page being drawn
  whole (Now Playing's first draw, a repaint) pushes its pieces plainly,
  as before: nothing of a 40 ms draw is whole to the eye. And with no scan
  to go by (a panel that doesn't answer, the screen dark, inside a move's
  own hold) the push is the plain one. A picture too tall for its hold to
  stay clear of the scan (over 145 rows at full width: none is) would go
  as before too. MEASURED on the owner's Core2, 2026-11-27, in one build
  with the pictures as before and whole by turns (the console's `uiw0` /
  `uiw1`, which counts them and says of each, by how long its hold really
  took, whether the scan came on its written line: `ScanSync::met()`), an
  MP3 decoding in silent test mode, nothing in the session moving the
  player's place:

  | | as before (`uiw0`) | whole (`uiw1`) |
  |---|---|---|
  | Now Playing's waiting panel shown and taken away from the console (`uiFw` / `uiF0`: what of the page changes with it; 2 runs, the screen dark for the later half of each) | 39 pictures: the scan on the written line of 19, 6 cut into | 44: none, none |
  | A finger along the seek bar for 2.6 s, then off it (2 runs) | 307: 96 and 62; 74 frames, a frame's draw 17.3 ms; the LCD's bus holds 5.7 ms each | 306: none, none; 74 frames, 17.6-18.0 ms; 3.3 ms each |
  | The Albums list, six flings (a row pressed and let go at each, the covers that land after; 2 runs) | 33: 12 at once under the moving list; of the other 21, 9; 13 of them all cut into | 27: 12 at once; of the other 15, none; none cut into |
  | ... those flings' frames | 54.1-54.4 a second, 28-30 % late | 54.0-54.8 a second, 29 % late |

  (Cut into: the hold took over twice its slowest and 1.5 ms. The flings'
  frames are the moving list's own, which this leaves alone. A whole
  picture's hold, 3.3 ms over a scrub's strips and readouts of 21 and 27
  lines, is between the two figures' 3.1 and 3.7; as before the bus was
  held 5.7 ms a time, the decoder's passes in it.) Two sessions the same
  day before the window took two figures (it had the slower one alone, and
  `uiw` counted the pictures begun outside it) said the same over 1,820
  more pictures: as before 13-22 % begun outside and as many cut into,
  whole none of either; a scrub's 83-85 frames and a fling's 54-55 a
  second both ways, 67-69 with nothing playing; and Now Playing after such
  pictures the same screenshot, byte for byte, as after a draw of the
  whole page. Not checked: by eye (the counts say where the scan was, not
  what the glass showed); a real finger; the seek bar under a real play;
  music over Bluetooth.
- **Navigation** (`NavModel`, host-tested): five tabs (Now Playing, Library,
  Queue, Dance, Output), a stack of pages each. A tab tap switches (the tab
  keeps its stack); a tap on the current tab takes it to its root (the Queue:
  back to the playing track); "‹" in a header pops. Each stack entry keeps its
  page's scroll position and expanded row. Deeper than 8, the oldest page
  above the root goes.
- **The pages' objects** (`ui/Page.h`, `ui/Pages.h`): a page of the UI is an
  object in `ui::Ui`, made once (no heap churn); what it shows at a place is
  in that place's stack entry, and `Ui::pageFor()` gives the object for an
  entry's kind. The Output tab's six pages are six objects since the pages'
  untangling (2026-11-27; one `OutputPage` served all six kinds until then,
  through 2 switches and 35 tests of its kind): the root (`OutputPage`),
  `PairPage`, `AutoDjPage` (a `FilterOwner` too), `LanguagePage`, `AboutPage`
  and `DeviceInfoPage`, each with its own state, a file each but About's two
  (`src/ui/OutputPage.cpp`, `PairPage.cpp`, `AutoDjPage.cpp`,
  `LanguagePage.cpp`, `AboutPage.cpp`). What they share is `OutputTabPage`
  (the header and its touch, the list's, the way in and out, the console's
  line) and `ui/OutputParts.h`'s pieces (the radio, the spinner and its
  step pushed alone, the signal bars). The Library tab's list pages are
  two objects since 2026-11-29 (one `LibraryPage` served its eight kinds
  until then, the stats' three through 25 tests of its kind): `LibraryPage`,
  the Library's own lists (the root's views, an artist, an album, all an
  artist's tracks, a folder; the Albums list's mood filter; the view
  tiles' faces and their Stats, the way in to the stats), and `StatsPage`, the
  listening stats' hub, shelves and Last 7 days (`src/ui/StatsPage.cpp`,
  `LibraryStats.cpp` until then). What they share is `LibraryTabPage`
  (`src/ui/LibraryTabPage.cpp`: the place shown and the way in, what plays
  and its mark in the rows, a cover arriving, the rail's names, a row's and
  a container's Play, Play next and + Queue with their toasts, a held
  row's sheet, "Auto DJ from here"), `ui/LibraryParts.h`'s pieces (the
  three actions' names, the stats rows' recipe and bars, an album's row)
  and the tab's header texts (`LibraryTexts`, in the `Ui`: one of the two
  pages shows at a time, and each writes a text anew before the draw that
  reads it). A page says what its rows are, which holds what plays and
  what a row's action does (`rowAt()`, `playingRow()`, `onRowAction()`).
  The code moved function by function (a script: every line of the two old
  files carried once, or one of the 25 tests dropped), and an album's row,
  which both draw, is one inline piece. The Library's search adds a third
  object, its keys (`SearchPage`: no list, so not a `LibraryTabPage`; it
  draws its own header), and its results to `LibraryPage`'s kinds
  (`SearchResults`; "The Library's search", below). A found album's row,
  but the one that plays, is `LibraryPage`'s own copy of that inline piece,
  its name and line through `drawFound()` (`drawLibraryRow()`): a change
  to the piece's look goes in the copy too, and in the keys page's
  previews (`drawPreviewRow()`: "The search keys", below).
  **`ui::Ui`'s size is the owner's call, byte for byte** (a `static_assert`,
  `src/ui/Ui.cpp`): 9,416 B until then (S3b's "Byte-exact", 2026-11-22: its
  new bytes in padding holes), and for the untangling one TLSF block up
  (2026-11-27: the carve is the size and 12 B rounded to 256, 9,472 B
  before and 9,728 B now, so up to 9,716 B; 256 B of PSRAM for good, and
  the heap after it laid out 256 B on, so heap figures against older
  builds need a new baseline), pinned again as each part lands. The six
  objects made it **9,520 B** (+104: each of the five new ones has its own
  20 B of bases and touch state). IRAM, `.data` and `.bss` are main's to
  the byte; the image is 3.9 KB larger (six vtables, the console's `uiO`).
  The stats' pages as their own object made it **9,584 B** (+64:
  `StatsPage` is 68 B, the 60 that a list page of the Library tab is and
  6 of state; `LibraryPage` went from 836 B to 608, and its header texts are
  the tab's now, `LibraryTexts`' 224 B); IRAM, `.data` and `.bss` again
  main's, the image 2.3 KB larger.
  **The list's row source** (`ListView::Source`: what a page hands the
  list) was 32 hooks, 19 of them answered by one page alone; since
  2026-11-29 it is a core of 19 that every list has (its rows and their
  draw, the top bar and a row's bar, a tap, a hold, the empty state and its
  line, what plays tinted) and three parts that are interfaces of their
  own, handed out by the source (`nullptr`: none): `HeadRows` (rows of the
  source's own above its data rows: the top bar as a row, the Albums
  list's filters and the Artists list's stats row; a lead row, Most
  played's tray), `Rail` (rows sorted by name: the A-Z rail's rows, a
  row's name, the jump grid's title; `alphabetical()` is gone,
  a rail with rows says it) and `Selection` (the Queue's selection mode).
  The Library tab's list pages have the first two, the Queue the third,
  the Output tab's none (since 2026-12-09 a playlist's page has the
  third too while it is in edit mode: `LibraryPage::selection()`, the
  Library section's "A playlist's edit mode"). Five hooks one page alone answers are left in the
  core, each a list's own matter with a default: a tap with its place on
  the row (the Output card's buttons), and the stats pages' rows that are
  no control but say why, rows still to come, and a body drawn in the
  rows' place. Nothing a page does moved: its functions are the same, the
  list asks them through the part. It made `ui::Ui` **9,608 B** (+24: a
  pointer for each part a page has, two in `LibraryPage` and in
  `StatsPage`, one in `QueuePage`, and 4 B of the `Ui`'s 8-byte
  alignment); `ListView` is 432 B still, IRAM, `.data` and `.bss` main's.
  The A-Z rail's thumb taken out for three buttons (2026-11-30, "Lists"
  below) gave 48 B back, **9,560 B**: 24 of `ListView`'s (408 B since)
  and 24 of the rail scrub's counts (20 B, and 4 B of their alignment).
  Now Playing's volume keys (2026-11-29, the volume design's E1) made it
  **9,568 B** (+8: each of the page's two instances, the page and the
  glance, keeps when the level's value goes, 4 B).
  The Library's search made `ui::Ui` **9,608 B** (+40 over main 8324f5d's
  9,568, `SearchPage`; gdb, 2026-11-27: its 8 B of base, the engine's 12 B
  handle, its clock, the keys as drawn, the work's time, the finger, the
  keys waiting and their count, whether the work is the fold, and 1 B of
  padding); IRAM, `.data` and `.bss` main's to the byte again, the image
  21,680 B larger (against main 8324f5d, 2026-11-30); not yet on a device.
  The search keys (Output > Search keys) stayed in it: their board took
  that byte of padding, and OutputPage's row's drawn board one of its own
  (before `drawnScreen_`), so ui::Ui is still 9,608 B; IRAM, `.data` and
  `.bss` main's again, the image 12,816 B larger than PR #82's (4,761,344 B
  on `core2`, 2026-11-30); not yet on a device.
  The equalizer (Output > Equalizer, 2026-12-03; [EQ.md](EQ.md)) is the
  Output tab's seventh object, `EqPage` (`src/ui/EqPage.cpp`): what its
  rows show, what a tap does, where a row is a control and which rows a
  change draws again are lib/core's `EqView`, host-tested. It made
  `ui::Ui` **9,640 B** (+32 over main 74e4ca8's 9,608; gdb: `EqPage` 28 B,
  the 20 B each page of the tab has and 7 B of what its rows show;
  `AppState` 496 B to 504, the setting and its precut; less 4 B of
  alignment the two took up; the root's Equalizer row's drawn preset is
  `OutputPage`'s last padding byte, so that page is 60 B still). IRAM is
  main's to the byte; `.bss` is 1,352 B and `.data` 80 B over it, the
  audio's and the settings' (`EqStage` in `BtSink`, 1,324 B; EQ.md
  section 9), not the UI's; the image is 16,576 B larger (4,778,560 B on
  `core2`). Run on the owner's Core2 by hand on 2026-12-03 (EQ.md section
  10.1): 60 taps on the page acted on, 10 with nothing to do did nothing,
  21 saves; a tap was never a slow event, and the pass after a preset's
  tap, which draws up to seven rows again, was 42-43 ms without music
  and up to 90 ms with it.
  A band's row there has controls of its own and room before them (its
  name, then [-] and [+]), which no list had: `ListView::Source` gained
  `pressableAt()` (a sixth hook one page alone answers; by default the
  row's `pressable()`), and the touch rules ask it with the finger's place
  (`listtouch::Host::pressable(row, x, rightEdge)`, test_list_touch), so a
  touch on the name, or on a sign with the band at its end, neither lights
  the row nor ticks, and its tap does nothing.
  **The playlists' step 2a** (2026-12-08; the files and the store in
  Library and queue's "Playlists", the view, the page and the name pad
  below) adds a page kind and no page object: a playlist's page is
  `PageKind::Playlist` (21, the last, so the kinds before it keep their
  numbers), served by `LibraryPage` as `SearchResults` is, and the
  Playlists view is the root's fourth view (`LibrarySegment::Playlists`,
  3; `kLibrarySegments` 4, NVS's `kLibraryViews` with it). What they show
  is the host's (`UiHost`'s playlists block, every method with a no-store
  default; main.cpp's `MainUiHost` forwards to `app/PlaylistStore`), read
  anew at each draw, never kept. The name pad (`ui/NamePad`, Overlays
  above) is a PSRAM object made at its open, 72 B. The Ui's side of the
  playlists (the pad's open, close and Save, the toasts, the news pass,
  `uiY`) is a file of its own, `src/ui/UiPlaylists.cpp`, as `UiConsole.cpp`
  holds the console's. `ui::Ui` stays **9,640 B** (gdb): the pad's
  pointer is the 4 B before `motion_` (after `statsView_`, offset 9572),
  the toast's look the byte after its `idle_` (`Toast` 156 B; offset 1379
  in the Ui); `LibraryPage` stays 616 B with four views (`segScroll_` 4 B
  longer, paid by `topRight_`, an `int16_t` now in the 2 B after
  `albumsTop_`) and the New playlist row's ask in the padding after
  `filter_`. The Ui's holes at 9516, 4412 and 8788 and the sheet's at
  its 765 are left free (2b's and 2c's; 2b took the sheet's, 2c the Ui's 9516, below). `.bss` is 16 B over main's: the
  console's `Y` action (a `std::function`, `SerialConsole` 944 B); the
  store's pointer (after the queue's object) took the 4 B of alignment
  padding that sat before the library's. The
  image is 35,176 B larger (PlatformIO's Flash figure: 4,698,755 B on
  `core2` and 4,698,787 B on `core2-dio`, against 4,663,579 B and
  4,663,611 B for main 364f41b built here; RAM 63,112 B against
  63,096 B).
  **The playlists' step 2b** (2026-12-09; the add, its Undo and the
  store in Library and queue's "Playlists", the picker, the split row
  and the toast's Undo below) adds a page kind and again no page object:
  the playlist picker is `PageKind::PlaylistPick` (22, the last),
  `LibraryPage`'s, pushed on whichever tab asked for it (`Ui::pageFor()`
  serves it on any tab, as `Ui::accent()` gives it the Library's violet
  there). Its Ui side (the way in, the edge that keeps it transient, a
  pick and the add's toast, the add's Undo, the memory check's
  give-back, its console forms) is a file of its own,
  `src/ui/UiPlaylistPick.cpp`, beside `UiPlaylists.cpp` (the name pad,
  its Save, the news pass). No byte was added: `ui::Ui` stays **9,640
  B** (gdb), every new byte in a hole: `pickDue_` (a picker's push due
  once a sheet's answer is done) the Ui's 15, the byte after
  `underOwed_`; the hold sheets' split row (`Sheet::split_`) the sheet's
  765, after its `up_` (`Sheet` 768 B); the picker's tapped row
  (`LibraryPage::pickAsk_`) `LibraryPage`'s 574, after
  `newPlaylistAsk_` (`LibraryPage` 616 B); whose Undo the toast offers,
  a bit of its look byte (`Toast::kLookPlaylistUndo`, 4; `Toast` 156 B).
  The Ui's holes at 4412, 8788 and 9516 are still free (2c's: it took
  9516, below), and
  `ListView` 408 B, `NamePad` 72 B, `NavModel` 652 B as they were. The
  store's object grew in PSRAM (56 B to 232: the picker's line, the
  item's count, the last add's Undo). IRAM, `.data` and `.bss` are
  12e940e's to the byte (RAM 63,112 B); the image is 18,420 B larger
  (4,717,175 B on `core2` and 4,717,207 B on `core2-dio`, against
  4,698,755 B and 4,698,787 B for 12e940e built here: `.flash.text` and
  `.flash.rodata`, the add, the picker and the six strings in ten
  languages). One owner's call took no byte (2b's call 39): a picker
  opened on a Library stack already 8 deep (`NavModel::kMaxDepth`) costs
  that tab its oldest page above the root, as any deeper push already
  does, and closing the picker doesn't bring it back (a saved `PageRef`
  would have cost 16 B: 9,656 B and the pin moved).
  **The playlists' step 2c** (2026-12-09; the edits, the rename, the
  delete and the Undo record in Library and queue's "Playlists"; a
  playlist's edit mode, the More sheet, the rename pad and the delete
  dialog below) adds no page kind, no page object and no byte: `ui::Ui`
  stays **9,640 B** (gdb). A playlist page's edit mode is a PSRAM
  object, `ui::PlaylistEditor` (44 B: its ticks, a `BitSet` over the
  page's shown rows whose bits are PSRAM too, 4 B a 32 rows; the seq,
  lines and rows' order of the doc they are over; what its More sheet
  or delete dialog asks; the bar's press and whether the touch went
  down on the bar), made at the Edit pill's tap and given back when
  edit mode ends; the Ui's pointer to it, `plEditor_`, is the 4 B after
  `fps_`, offset 9516, the hole 2a and 2b left (4412 and 8788 are still
  free). It is the list's `Selection` (`LibraryPage::selection()`), as
  the Queue's mode is, so `ListView` (408 B), `LibraryPage` (616 B),
  `LibraryTabPage` (68 B), `Toast` (156 B) and `QueuePage` (376 B) are
  as they were. Its Ui side is two files of its own,
  `src/ui/UiPlaylistEdit.cpp` (the editor's life, the bar, an edit's
  answer) and `src/ui/UiPlaylistEditMore.cpp` (the More sheet's
  answers, the delete, the console's `uiYe`), beside `UiPlaylists.cpp`
  and `UiPlaylistPick.cpp`; the bar's drawing is `src/ui/EditBar.cpp`'s,
  whose Remove N the Queue's selection bar now shares. The name pad grew
  4 B in PSRAM (`NamePad` 72 to 76 B: rename mode's playlist), the store
  272 B (232 to 504 B: the Undo's slot, `playlistfiles::UndoSlot` 312 B,
  in place of 2b's 40 B record and its mount, and the mount the held
  doc was read on; all of it gdb's) and a playlist's doc 8 B
  (`playlist::Doc` 112 to 120 B: the line map's two pointers and the
  file's size). RAM (`.data` and `.bss`) is 89f573f's to the byte,
  63,112 B; the image is 31,328 B larger on `core2` (4,748,503 B
  against 2b's 4,717,175 B; `core2-dio` 4,748,535 B against
  4,717,207 B): the edits, the record, edit mode and the nine strings
  in ten languages, all of it flash.
  **The console's commands have files of their own** (2026-11-29, the
  round's housekeeping; they are in every build still, the release's
  checks drive the device through them). The UI's (`ui...`:
  `Ui::printState()`, `command()` and what it hands on, the languages,
  the mood filters, the text path's check, the Output tab's pages, the
  listening stats' `uiS` and its made-up views) are `src/ui/UiConsole.cpp`,
  members of `ui::Ui` as before: `Ui.cpp` went from 3,644 lines to 2,926.
  The Library's search's (`uiQ...`: `Ui::searchCommand()` and what it
  hands on) joined them in `UiConsole.cpp`.
  main.cpp's commands and benches (`s`, `l`, `q...`, `a...`, the spike's
  screens and `uil`, the scripted finger, `R...`, `G...`, `O...`, `B...`)
  are `src/app/MainConsole.cpp`: `main.cpp` went from 4,458 lines to
  3,767. They drive the player's own objects, which stay defined in
  `main.cpp`, in the order they are built in; fifteen of them and nine of
  its helpers are no longer file-local but `mainparts::`
  (`src/app/MainParts.h`: a namespace, so `queue`, `input` or `screen`
  can meet no library's global). The functions moved whole (a script:
  each line once; the only edits are `static` dropped and one call
  through a named helper); the console's table of keys stays in
  `main.cpp`, as do the sleep timer's and the idle power-off's commands,
  which sit with their logic. IRAM, `.data` and `.bss` are main's; the
  image is 0.7 KB larger (calls across two files that were inlined in
  one). For the same reason the loop task's stack under a few commands
  moved by a frame (read from the objects' frames: `l` and `G...` about
  32 B deeper, the scripted finger and `qa` 16 B deeper, `Bs` 32 B
  deeper, `ui...` about 64 B shallower; the others the same), so the
  figures in "The loop task's stack" for `l` and `ui` are off by that
  much until the console's own lines are read again (`l`, `G`, `qa` and
  `Bs` were not run in the session below).
  **All three checked on the Core2** (2026-11-29; one scripted session of
  screens and one of motions each on main f02d7e2 and on this tree,
  silent test mode, the screen kept awake, no row tapped or held: the
  taps were the root's segments, a header's back arrow and the A-Z rail,
  whose grid the console's back closed; the stats' pages also under the
  made-up views 1, 2, 3 and 6, look only, since this card's shelves are
  mostly closed in its first month). **31 screens of 31 are the same
  pixel for pixel**: the root's three segments at their top and three
  rows down (the entry row, the filters row, covers), the jump grid, the
  hub, each shelf (the tray and the top bar, ranked rows, headings, Not
  played yet's 587 albums with their covers, a closed shelf's line),
  Last 7 days, the empty hub, the hub with no clock and with no card,
  the Queue and the Output root. The session's notes are the same line
  for line (156; each page's `ui` line, `uiS`'s lines with the rows' ids
  and figures, `uiL`, `uiM`, `uir`, `R`) but one: the build on the device
  also carried a console switch for a trial of the A-Z scrubber (`uirt`,
  left off, and drawing nothing differently while off; it is not in this
  tree), and that line names it. The motions, one run a build:

  | | main | this tree |
  |---|---|---|
  | Four flings (Artists) | 68.1 fps | 68.9 fps |
  | The A-Z rail down Albums in 3 s | 47 bands, 53.1 ms a band, the thumb 122 times | 48, 52.7 ms, 120 times |
  | Four flings caught and pulled back | 52.8 fps | 52.6 fps |
  | Four flings, an MP3 decoding | 65.4 fps, ring never under 1,364 ms | 65.3 fps, 1,311 ms |
  | Pulled back, an MP3 decoding | 48.8 fps | 47.5 fps |
  | The Queue's fling | 67.4 fps | 69.8 fps |
  | The bench: a row; the band in place | 3,568 us; 38.3 ms | 3,578 us; 38.0 ms |

  No underrun in either; the pictures put in place the same where no
  cover arrives (8, 7, 24, 8 and 4), and the stats' staging lines the
  same in the same order. The heap at the boot is the same to the byte
  (PSRAM's lowest free over `setup()` 730,992 B, the hold's top block at
  the same address), and at the sessions' ends `ram=73K min=61K
  psram=541K pmin=66K` in both. The loop task's stack, the least left
  under a console command of the screens session, is a little more than
  before: `uiS<n>` 4,008 B for 4,168, `uiSh` 4,056 for 4,184, `ui<n>`
  4,136 for 4,296, `uiSw` 4,216 for 4,264, `uiS` 4,744 for 4,808, none
  near the 1,536 B mark. The queue and the resume point were as found
  after every session and no one pressed the device. NOT CHECKED: a tap
  or a hold on a row and the Queue's selection mode (they act: the
  reviews' reading of the code, and a hand), Bluetooth, and the console's
  commands that were not run.
  CHECKED on the owner's Core2 the same day: the code before (with `uiO`
  alone added to it) and after, the same scripted session on each (silent
  test mode; every page opened from the console and moved three rows a
  drag; no setting touched). Of 20 screens (the root from top to bottom in
  6, Auto DJ in 2, Language in 3, About in 4, Device info in 4, Pair) 16
  are the same to the pixel, and the 4 others differ in what differs:
  About's Version row names each build's own ELF (2 screens); Device
  info's RAM row had the internal heap's largest free block at that moment
  (63 K and 55 K; free 73 K and the lowest 61 K on both, as all through
  both sessions); Pair showed what its search had found (nothing yet, and
  a TV). The header's arrow, the console's back and the tab tapped again
  go where they went; `uiMe` over Auto DJ opens its editor; Pair's search
  starts on the way in. The heap is as foretold: PSRAM's lowest free over
  the boot 730,992 B for 731,248 (256 less); Auto DJ's join's kept block
  256 B on (the same 155,586 B, the same 303,348 B at its peak) and the
  largest free block after it the same 524,276 B; the listening stats'
  top block where it was, the same 67,508 B above it; the Albums' mood
  filter's carve the same 7,044 B; the sessions' lowest free PSRAM 66 K
  on both. Not checked: by hand; a tap on a setting's row, a language
  picked, a pairing made (their code moved as it was); the first boot's
  language picker.
- **The tab bar** (`TabBarModel`, host-tested for layout and redraws): 36 px
  at the top, in the panel's fixed area. Tabs 0-53, 54-107, 108-161, 162-215
  and **Output 216-319, to the screen's edge**: the user's panel reads the
  right side up to 45 px too far right and stops at 319, so a reading clamped
  there is the Output tab wherever it's corrected to. The **volume is part of
  the Output tab** ("60%" beside its icon; a separate chip in the corner took
  every tap meant for the Output tab), with the battery in the same cell. The
  active tab gets a plate, a text label and an underline **in its section's
  colour** (Now Playing coral, Library violet, Queue teal, Dance pink, Output
  blue; the page headers and primary buttons carry it too). The label sits
  on the plate when it fits; the Library's and the Queue's may run over
  the plate's edges, centred, up to 72 px, into the label row of their
  neighbours, which show no label (German's "Bibliothek"); wider than that
  the tab shows its icon alone, the plate and the underline saying which
  (Japanese's and Russian's Library, German's Queue: `tabbar::labelFit()`).
  A tap is still the cell's tab wherever the label runs. Status: the Now
  Playing icon's EQ bars move 4 times a second while playing, with a progress
  hairline (dotted while the length isn't known); the Queue's up-next badge
  (flashing for 1.5 s when tracks are added, not for Auto DJ's own
  appends: `queueview::badgeFlashes()`); the Output icon's colour is the
  Bluetooth state (cyan connected, amber connecting, red lost or a
  connection that failed); the EQ bars lie flat in amber while a play
  waits for the headphones; a 7 x 7 moon in the Now Playing cell's corner
  while a sleep timer runs (amber while it fades). The Library
  icon is a record half out of its sleeve, unlike Now Playing's bars. Only
  the cells whose state changed are drawn (a 54x36 push, ~1 ms).
- **Texts that must fit**: every text the UI draws is in the catalogue,
  `i18n/en.json` (one file a language; `uistr::tr()`: docs/I18N.md, phase
  3), each with its room (the font, the pixels, the lines); the rooms are
  `lib/core/UiText.h`'s too. `test_ui_strings` measures every text of
  every language in every room it has, and `test_ui_library` the
  layouts' details, with the firmware's own DejaVu data and CJK store (as
  it does the tab bar's), so a label cut to "Remov…" or "Tap ag…" on the
  device fails a host test. Where a language is wider than English, the
  layout gives way, never the text: a button's or a pill's label is
  centred with 2 px a side or more, and drawn in Small when its own font still
  doesn't fit (the Dialog's rule: the Bluetooth card's buttons, the
  lists' and the Queue's bars, the settings' and the sleep timer's pills,
  the header's pill past its budget; the Library's view pill and view
  tiles draw their names from a fixed x instead, Bold, else Small, in
  their room); a button
  with an icon shows the icon (the toast's, the tab bar's); a line with
  counts or a name has a shorter form (About's library, the Library row's
  title) or cuts the name and keeps the rest (the hold sheet's title).
- **The language**: the mobile app's ten (English, Deutsch, Español,
  Français, Italiano, 日本語, Polski, Português, Русский, 中文), each
  named in itself; one whose catalogue isn't in `i18n/` yet draws English,
  and one whose catalogue lacks a text draws that text in English
  (`uistr::tr()`; the Library's search's 20 in all nine, for now:
  [I18N.md](I18N.md#still-to-do-in-phase-3)).
  Saved in NVS `ui`/`lang` (schema 3) and read at boot before any text is
  drawn (`app/UiLang`). **Output > Language** lists them (full-width rows
  hit by y); a tap uses one at once: saved, and everything drawn again in
  it (`Ui::chooseLanguage()`: the tab bar, the page, the tips; a sheet,
  dialog, toast or HUD up goes, its text being the old language's). A
  fresh unit (no language saved, the tips never seen) starts on that page
  as its picker, with no back arrow; main.cpp's first-boot touch check
  waits for the pick, so it speaks the language picked, and the tips
  follow both. An update from an older firmware is English with no picker
  (NVS schema 3's step). [I18N.md](I18N.md), phase 3.
- **Overlays**: the **toast** (with Undo for 4 s after a queue edit, else
  1.8 s) sits at the **top of the content area** (y 36-71, over the page
  header: the usability walk found the spec's bottom toast right above
  BtnC); the pages' drawing leaves those rows alone while it's up
  (`gfx::setCover`), and the header is redrawn when it goes. One line when
  it fits; "Plays next: <name>" whose name doesn't fit beside View and
  Undo (54 px pills, their hit areas 190-249 and 250 to the edge) takes
  two lines, "Plays next" small over the name, and the buttons become
  icons (Undo's arrow, View as the Queue tab's icon; hit areas 228-263 and
  264 to the edge), so the name has 216 px (Body, else Small): "Can'T
  Tell Me Nothing" and "Harder, Better, Faster, Stronger" both fit. The
  two lines go by the rows they ink (`uitext::toastLines()`, `TextInk`),
  a clear row between them inside the card, which takes all 36 rows when
  they need them (CJK's 16-17 px glyphs: AUTODJ.md 9.6). The
  buttons are the icons too, the text on one line beside them when it
  fits, whenever a label doesn't fit its pill (German's "Rückgängig":
  `uitext::toastIcons()`). It
  stays 36 px tall: a taller toast would reach the list's hardware-scrolled
  band, which carries whatever is in it along with the list. The header's
  ‹ (and its pill, when the toast has no buttons) still works under it: a
  touch there hides the toast and goes to the page. **Sheets** have a ✕
  pill in their title row, all rows alike but a main choice (the Library's
  Play, Bold in the accent) and one that can't be taken back (red). The
  **volume sheet**
  (an Output card's volume; until the volume design's E1, Now Playing's
  volume button too; mockup 04): from y 124, the output and its
  volume, − and + (to the edge), a slider to tap or drag in 5 % steps
  (nothing changes on touch-down, and a touch in its first 300 ms is
  ignored: a quick second tap on the chip that opened it would land on
  the slider); closes 3 s after the last change, on a tap above it or a
  tab. Its steps
  go through the host's `stepVolume()` as the buttons' do (relative to the
  last one asked for, since Bluetooth applies them on its own task: the
  volume read back lags a drag), so AbsVolumePolicy and BtControl see
  nothing new. The **jump grid** (the A-Z rail's letters; mockup 08) covers
  the content: '#', A-Z in 7 x 4 cells of 44 x 41, the letters with no rows
  faint and inert, the list's letter outlined; a letter with more than 16
  rows opens its second level, the letter and its 26 two-letter starts
  ("Ka", "Ke", "Ki"... in the library's folding: "Kæthe" is "Ka"), with a
  way back (`JumpIndex`, host-tested: binary searches on the names, no
  index, no memory). In 5,000 artists any one is three taps and a short
  scroll away. Over a Library list its last cell at the first level is
  the search's way in (a magnifier: the Library's search, below; faint
  with no index or behind the update's fence), and each level has a
  sheet's settle: a touch within 300 ms of its opening goes nowhere (a
  double tap on the rail's letters' button lands there, on M or T; one
  on a big letter, on its second level; one on '<', on the search's
  key). The **volume
  HUD** covers the tab bar for 1.5 s after an A/C hold or the headphones'
  volume keys, with or without absolute volume (20 blocks and the value; a
  change within 2 s of connecting is the link-up cap, not shown; a B hold
  says where the output went and whether it paused); a tap on it still switches the tab. The
  volume sheet is **per output**: Now Playing's opens the active one's,
  the Output cards' chips the speaker's or the headphones' whichever
  plays (`UiHost::stepOutputVolume()`: the active one's as the buttons
  do, the headphones' as their own keys do, the speaker's directly). The
  **coach cards** (first boot, once, after a fresh unit's language picker
  and touch check: NVS `ui`/`coach`; About's "Show the
  tips again" and console `uic`): the three red buttons' clicks and holds,
  each over its button with an arrow down to its dot, then "tap the tab
  you're on again: back to its start"; a tap anywhere goes on, a tab tap
  ends them. A **sheet**
  (from the bottom, rows of 40 px: up to 3 in the list's band, 3 rows
  from y 80; 4 rows rise into the header row, from y 40, never onto the
  tab bar: Now Playing's playback menu, its navigation menu since the
  playlists' step 2b, and the Library's long-press sheet
  on a track the Auto DJ index knows, `lib/core/SheetLayout`; a touch
  that starts within 300 ms of its opening goes
  nowhere, as on the volume sheet, so a double tap never picks a row; a
  row can stay up and show its new state, Now Playing's Shuffle, Repeat
  and Auto DJ; the last row can be **split** in two halves, each its own
  answer: below) and a **dialog** (modal, the tab bar
  still works; optionally an icon, a live status line and a red primary
  button, on the right or, the format's second question, the left; that
  question's in the hold mode, answered only by a hand's finger the loop
  saw on it for 2 s, `lib/core/HoldButton`, the buttons' hit areas
  `lib/core/DialogLayout`;
  which touch answers a dialog, `lib/core/DialogTouch`, host-tested, the
  Dialog drawing what it says changed, that control alone)
  freeze the page under them; one that opens while a finger is
  on the page (the headphones' drop dialog) ends that touch for the page (a
  Cancel), so its lift can't act or draw under it. When a toast goes, the
  header row it covered is drawn again (`Ui::uncover()`); a page with no
  header (Now Playing, the Dance tab) draws that row alone too since
  0.12.0 (`repaintHeader()` overrides: Now Playing's top fills, the title
  strip's and the cover's rows in it, from the cover's sprite as drawn;
  the Dance tab's rows above its box and panels, the box's own, its two
  top panels; each used to draw all of itself, ~40 and ~50 ms a toast),
  and every
  sheet up over it (the "..." sheet, the Sleep timer sheet, the volume
  sheet) is drawn again after it (found on the device: the fade toast's
  +10 min over the Sleep timer sheet left the sheet up and live but unseen,
  and a tap on "..." hit its Turn off). All are opaque and drawn
  through the list's scroll mapping, so they land right over a scrolled
  list. After an add (Play next, + Queue) the toast also has **View**: the
  Queue, scrolled to the first added entry (found by its queue key). The
  **mood filters' editor** (`ui/FilterSheet`, docs/MOOD-FILTERS.md 4.3,
  7.1; the frames `grid-*` in `docs/img/mood-filters/`) is an overlay over
  the whole content area (y 36-239, its own card in the overlays' panel
  sprite), not a pushed page: the tab bar stays live, and it closes as a
  sheet does (`closeModal()`: a tab, the language, the fence, a dialog or
  a sheet). Its title row is Clear, the count ("312 of 1,741 albums",
  amber at 0) and a cross; then three trays (Happy | Neutral | Sad,
  Relaxed | Neutral | Aggressive, Instrumental | Vocals beside the level
  cell, Strict / Standard / Loose with its dots) and three chips
  (Acoustic, Party, Danceable). A tray picks one (a second tap lets it
  go), the chips any, the level cycles and alone filters nothing, Clear
  empties it and stays open. Choices apply at once: the tap's cell is
  pushed first, then the owner works out what fits (`FilterOwner::
  setFilterWord()`, the pass), then the count. The cells, their font (Body,
  or Small for the whole grid: Polish and Russian), widths, wrap and hit
  tests (each split skewed right for the lab panel's x) are
  `lib/core/FilterGrid`'s, host-tested in test_ui_filter and, with the
  firmware's fonts in every language, test_ui_library. A toast up when it
  opens goes, its Undo with it; one arriving while it is up covers its
  title row, and a Down there goes nowhere. A touch within 300 ms of its
  opening goes nowhere, as on a sheet. The Albums list opens it in the
  Library's violet, counting albums; Auto DJ's page's Smart filters row
  (`AutoDjPage`, a `FilterOwner` too) in its tab's accent (Now Playing's
  coral; the Output tab's blue until 0.16.0), counting tracks, each tap
  applied and saved through `UiHost::autoDjSetMoods()`, whose count the
  editor shows; its close on a change settles it
  (`UiHost::autoDjMoodSettled()`) and draws the page's rows again.
  The **playlists' name pad** (`ui/NamePad`, 2026-12-08, the playlists
  design's Name frame; its Ui side, `Ui::openNamePad()` and the rest, in
  `src/ui/UiPlaylists.cpp`; host-tested in test_playlist_name and, with
  the firmware's fonts in every language, test_ui_playlists; not yet on a
  device) is an overlay of the same kind: over the content area (y
  36-239) in the overlays' panel, the tab bar live, not a page, closed and
  cancelled (its text gone; until 2b a stash of the queue's tracks with
  it, which since 2b is the picker's and stays) by
  a tab, a push, a dialog, a sheet, the language, the fence or a screen of
  its own (`closeModal()`); a PSRAM object, 72 B (76 since step 2c:
  rename mode's playlist), made at its open and
  given back at its close (the Ui's pointer in its padding). It opens from
  the Playlists view's New playlist row (`For::New`: its Save makes an
  empty playlist and shows its page) and, since step 2b (2026-12-09),
  from the playlist picker's New playlist row (`For::FromPicker`: its
  Save makes the playlist with the picker's item; ‹ goes back to the
  picker, its item kept; in the picker's violet on any tab, `Ui::accent()`;
  until 2b, `For::FromQueue` from the Queue's More… > Save as a
  playlist…, the queue's ids stashed first, which now goes through the
  picker); since step 2c (2026-12-09), from a playlist's edit mode's
  More sheet, **Rename…** (`For::Rename`, `Ui::openRenamePad()`: below);
  refused behind the fence and with no store (their toasts),
  the picker keeping its item. Its header is the search keys' (`searchlayout::name`):
  ‹, the field (Bold, its end after "…" when long:
  `playlistname::tailFrom()` steps whole code points; the caret; while
  nothing is typed the default name, dim, after it), **Save** where the
  search's count pill is and as wide as its word (Bold within 76 px,
  `uitext::kNameSaveTextW`, else Small: German's "Speichern", French's
  "Enregistrer" and Russian's "Сохранить" are drawn in Small, with no
  short form; the field keeps 150 px of text or more), and the rule; then
  the letter grid's 28 keys, every one live. Typing is
  `playlistname::type()`'s: a capital first, lowercase after it (after a
  space too: "Road trip"), 24 bytes, a space only after a character that
  isn't one; a key refused is the double buzz, and delete's hold empties
  the field. The default name is "Playlist N" in the UI's language
  (`playlist.name_default`, 24 bytes at most in each), N the first number
  from the count + 1 that no listed playlist's name has
  (`playlistname::defaultNumber()`); the list it counts is the store's
  held one (the Playlists view's), else read at the open and held for the
  pad's life, and its Save checks against that list, so a Save reads the
  folder once. Save: the name trimmed (empty: the default) goes to
  `UiHost::playlistCreate()`, the toast's text formatted after it in a
  frame of its own (`Ui::playlistSaved()`). A name in use keeps the pad
  and its text under the amber "Name in use: Kitchen", whose header row
  ‹ and Save pass through as a page header's do (Save from x 240, the
  header pill's zone: Russian's Save, from 229, is hit there from 240, a
  tap at 229-239 hiding the toast first). A toast over the pad takes its
  own 36 px alone (y 36-71): the sleep fade's and the idle warning's
  take no tap below them here (elsewhere to y 77, `uitext::
  kToastButtonSlop`), so a reading at y 72-77 is the first key row's
  (its D to G under +10 min, Turn off and Keep on), a key, never one of
  those buttons. Made, the pad goes: New lands
  on the new playlist's page over the Playlists view with "Made" over the
  name; from the picker, the picker goes too (`back()`: the page under it
  entered anew) with "Added 3 tracks to" (or "Added 5000 of 19443 to",
  of the item's whole count, read before the create consumes the stash;
  "Made" when nothing could go in, test tones alone) over the name and
  View only (an Undo there would delete the new file, 2c's delete: the
  owner's call 4; since step 2c View **and Undo**, that step's decision
  D4, 2026-12-09: its Undo deletes the new playlist while it is as it
  was made, the store's `Made` record; Overlays' toast below), its 4 s
  counted from after the create and the page
  under's listing (until 2b, From the Queue on the Queue, selection mode
  ended, with "Added 3 tracks to" and View). Full ("Playlists full: 200
  at most"), the fence, no memory or a card that refused the write close
  it with their toast, timed from after the card work too (the fence's
  and a stale item's take the picker with it: its item is another
  index's). A touch within the settle time of its opening goes
  nowhere, as on a sheet; A and C change the volume (the HUD over the tab
  bar), and B does what it does under the filters' editor. Its log:
  `[ui] playlists: the name pad (a new playlist), its default "Playlist
  5"` (or "(the picker's item: 26 tracks)"; 2a's "(the queue's 26
  tracks)"), `[ui] playlists: the name pad closed (saved)` (or
  "cancelled: its back key", "cancelled: a tab, a push, another overlay
  or the fence", "full", "not saved", ...; 2a's "the library update's
  memory check took its tracks back" went with its stash: the memory
  check now pops the picker, and the pad over it with it). **Rename
  mode** (step 2c; `For::Rename`, `Ui::openRenamePad()`): over the
  playlist's page, edit mode and its ticks kept under it; refused as
  New's (the fence, no store, no memory) and, its playlist not read,
  with "Can't read this playlist"; the list read at its open as New's
  (a page holds none) and its Save checked against it. The field starts
  with the playlist's name (trimmed: a computer's name of 25-63 bytes
  is put in whole, and typing waits until deletes bring it under 24
  bytes, step 2c's call 23), the caret after it, no default name
  after the caret. Save (`Ui::renameFromPad()`, a frame of its own:
  `savePlaylistName()` stays the create's): an empty field is refused,
  the double buzz (a rename has no default: step 2c's call 18); the
  name unchanged (its trimmed bytes the stored name's, trimmed: a case
  change is a change) closes the pad with nothing written, no toast
  (`[ui] playlists: rename: the name unchanged: nothing written`; step
  2c's call 17); else `UiHost::playlistRename()`, the page read again
  first under the pad if the file changed or a write may have, then the
  answer's text in `Ui::playlistRenamed()`: "Name in use: Kitchen" keeps
  the pad and its text, as New's (another playlist of that name, ASCII
  case-blind, its own excepted); Ok closes it, the page under repainted
  with its new name and edit mode and its ticks as they were, "Renamed
  to" over the new name with Undo (the old name back while the file is
  as the rename left it); the fence or the card held, "Updating
  the library: a moment"; the file changed, gone or not whole, or the
  card mounted again (the page has read it again), and the playlist
  still read, the double buzz and the pad kept for Save again (`[ui]
  playlists: rename: the playlist was read again (...): Save again`),
  else "Can't read this playlist"; no memory, its toast; no store, no
  card answering or a write that failed, the amber "Couldn't save it to
  the card". ‹ closes it with nothing written, edit mode kept. Its
  log: `[ui] playlists: the name pad (a rename of 0000002a "Road
  trip")`, `[ui] playlists: the name pad closed (renamed)` (or
  "unchanged", "the same name", "not renamed", ...).
  **A playlist's toast** (`Ui::playlistToast()`; the toast's look byte,
  `Toast::kLookPlaylist | kLookTwoLines`, in the padding after its
  `idle_`) is "what: name" on two lines whenever its text has ": ", as
  each of 2a's and 2b's has ("Added 3 tracks to" in
  Small over "Road trip", the name whole in Body, else Small; host-tested
  at 1 to 5,000 tracks in every language; since step 2c a Remove's
  "Removed 3 tracks" is one line), with no Undo after the
  Playlists view's New (a playlist made is no edit of the queue); its View, 4 s, is the playlist glyph and
  opens the playlist's page over the Playlists view
  (`Ui::viewPlaylist()`), and a refusal's toast never keeps it as it
  keeps the Queue's View. **After an add** (2026-12-09, step 2b: the
  picker's pick) it has **Undo** too, the two as icons (Undo's arrow,
  the playlist glyph), "Added 12 tracks to" or "Added 6 of 12 to" over
  the name, its 4 s counted from `millis()` once the add and the page
  under's listing are done (`nowMs_` was read before them: a slow add
  near 5,000 lines would have shortened its Undo; the owner's call 36),
  and the playlist's id kept for both. **Since step 2c** (2026-12-09)
  every change of a playlist that has an Undo offers it on its toast,
  4 s from `millis()` after the card work: the picker's New ("Added 3
  tracks to" over the name, View and Undo: step 2c's decision D4), a
  Remove ("Removed 3 tracks", Undo alone), a rename ("Renamed to" over
  the new name, Undo alone) and a delete ("Deleted" over the name, Undo
  alone, over the Playlists view); a ▲ / ▼ hides one that is up (its
  record went with the move: `[ui] playlists: the toast's Undo went
  with the move (its record did)`), and a Remove's toast over the page's
  header covers its All / None pill for those 4 s, a tap there the
  toast's (step 2c's call 30). **The toast's Undo owner**: one
  toast offers the queue's Undo or a playlist change's (an add's in
  2b), told apart by a bit
  of its look byte (`Toast::kLookPlaylistUndo`, 4; every other `show()`
  resets the byte, so the bit goes with the toast) and one rule,
  `queueview::toastUndo()` (lib/core QueueView, host-tested in
  test_ui_queue): `Toast::undo()` is the queue's alone, so the 12 places
  that drop or watch QueueModel's undo read it unchanged (a refusal's
  note keeps the queue's Undo and View, never a playlist toast's;
  `qu` or a shuffle toggle takes the queue's Undo toast away, a playlist
  change's stays); `offersUndo()` is either (Auto DJ's news waits for both:
  `Ui::djUp()`); `undoesPlaylist()` is the playlist's, which `Ui::route()`
  sends to `Ui::undoPlaylistAdd()` (its 2b name kept: it takes back the
  store's one record, whatever its kind) before the queue's branch. Its tap
  asks the store (`UiHost::playlistUndo()`, the toast's playlist): the
  fence, the card held or no memory, refused before any card call, keep
  the toast (drawn unpressed, the miss buzz alone, its Undo still
  offered for the rest of its 4 s, `[ui] undo: playlist 0000002a (a
  rename): refused (the library is updating): the toast stays, its Undo
  still offered`, 2b's without the kind; the store keeps the record: the
  owner's call 35 of 2b; but a Remove's, which the fence drops: tapped
  after it lifts, "Nothing to undo"); any other
  answer ticks (after the card work), takes the store's news at once (a
  Playlists view, a playlist's page or a picker shown reads anew) and
  shows its answer for 1.8 s from `millis()`: "Undone", "Nothing to
  undo" (another playlist's, changed since, gone) or the amber "Couldn't
  save it to the card" (a failed write, no card answering; a delete's
  record is kept then, `[ui] undo: playlist 0000002a (a delete): the
  card failed (its record kept: Yu tries again once the card answers)`,
  and only `Yu` puts it back: step 2c's call 33). An Ok Undo of the
  picker's New closes that playlist's page if it shows, as a delete does
  (`back()`: the Playlists view under it lists anew, `[ui] undo:
  playlist 0000002a: its page closed (the playlist is gone)`), and
  takes it off the Library tab's stack wherever else it is (a tab left
  on it, a picker over it: `dropGonePages()`, `... its page taken off
  the Library tab's stack (the playlist is gone)`), so the tab never
  comes back to "Can't read this playlist" (step 2c's call 37); then Auto
  DJ's news that waited under the toast shows once that answer goes,
  all of it (`NewsWait::afterToast()`: the queue didn't change, so not
  `undone()`'s drop; host-tested in test_ui_autodj; a filter's change
  meanwhile drops a Once it held, as before; the owner's call 37).
  **The split row** (step 2b; the playlists design's Hold frame:
  `lib/core/SheetLayout`'s `kSplitX`, `kSplitLabelW`, `splitAt()`,
  `answer()`, host-tested in test_ui_nav and, with the firmware's fonts
  in every language, test_ui_playlists): `Sheet::open(..., split)` makes
  the last row two halves at x 160, the left's label the row's, the
  right's its detail, each centred in 144 px (Body, else Small: every
  language fits in Body, Japanese's "+ プレイリスト…" with 14 px to spare),
  a 1 px rule between them (y 9-31 of the row); a Down lights the half
  under the finger alone, and a tap answers where it landed: the left
  half the row's n - 1, as the whole row did, the right half n, one past
  the last row (`Sheet::kAnswers`, 5: a bit each in the Ui's `sheetStays_`
  and `sheetLeaves_` bytes). The right half begins at x 166 on a panel
  with no touch correction saved (`filtergrid::skew()`, the house's
  other splits' skew), and a clamped right-edge reading is the right
  half's. A split row has no detail of its own (`setDetail()` refuses
  it), and is never the primary or the red one. The Library's
  long-press sheets use it ("+ Queue | + Playlist…": the Library section
  below).
- **Lists** (`ui/ListView`, with `ListLayout`, host-tested): virtualised rows
  (a source gives a count and a row renderer; standard pieces for 1- and
  2-line rows, the number column, a disc, a 40x40 thumbnail slot, a
  chevron), 42 px items in the band y 72-239 on the LCD's **hardware
  vertical scroll** (`ListScroller`), inertia from `KineticScroll` with
  **flings capped at 2,000 px/s**, presses highlighted on the Down and acted
  on at the Tap (a drag never taps, nor does a press that stops a moving
  list: that one **takes hold of the list**, below), long press on rows that
  have a hold, a top action bar (a
  container's Play / Play next / + Queue) and **inline action rows** (a tap on
  a track opens its bar under it; `ListLayout` keeps the tapped row where it
  was and scrolls just enough to show the bar), and **selection mode**
  (checkboxes; `BitSet` in PSRAM: the Queue's, and since 2026-12-09 a
  playlist's edit mode). The right edge is an **A-Z rail** on long
  alphabetical lists (over 30 rows) or a thin scrollbar: both sit in the
  scrolled band, which moved them on every frame (the user saw the scroll
  bar jitter), so they are **hidden while the list moves** (their column
  cleared once, the rows pushed full width over it) and drawn again when it
  settles. **The rail is three buttons** (2026-11-30, the owner's: "replace
  the scroller with a bar with three buttons: an up arrow, a button to open
  the a-z letter select, and a down arrow"; `lib/core/ListRail`,
  test_list_rail): in its column of 36 px (x 284 to the edge, a finger's
  zone from x 280; the rows as wide as they were) three plates of 30 x 52,
  an up arrow, the letters' button ("A - Z", a letter a line: the plate is
  30 px wide) and a down arrow, drawn as the jump grid's cells are (the
  accent under a finger).
  - **An arrow's tap takes the list a page its way**: the rows the band
    shows whole (four), on a row, within the list (`listrail::page()`).
    **Held** (the touch's hold, 0.5 s) it pages at once, with the hold's
    double tick, and then every 0.3 s while the finger stays, a tick with
    each (`listtouch::repeat()`, which the list's pass asks:
    `ListView::pageHeld()`). At the list's end an arrow is faint and takes
    no press, and a held one lets go there.
  - **The letters' button opens the jump grid** (above), as a tap on the
    rail always did. It has no hold: a slow press is a tap.
  - **A page's rows are rendered first, then put on the glass together**
    (`listframes::pageInPlace()`, `Frame::Page`; `ListView::pageStep()`):
    a row a loop pass into its sprite, the glass as it was (the finger is
    read between two, so a second tap isn't lost), then the band drawn in
    place from them in one go. In place however near the page goes (the
    list's last page is a row or two away): a move of the band would take
    the rail's column with the rows and put it back a moment later. The
    rail is pushed again after the rows, as it is for where the list
    stands now (an arrow that reached the list's end, or left it).
  - **A drag that starts on the rail moves the list**, as one from a row
    does: the button lets go at the drag's start (the Down pressed the
    scroll too). Beside a list that moves the rail is off the glass, so a
    finger in its column catches the list as one anywhere on it does, and
    its tap is the stop it was, no button's.
  Its touch's rules are `ListTouch`'s (test_list_touch: each by itself,
  then 120,000 events on 300 lists in orders a finger gives and orders it
  never does: no button left drawn pressed without a finger on it, no page
  asked of an arrow with no list its way, the scroll let go when the touch
  is over). MEASURED on the Core2 (2026-11-30; Albums of the 1,761-album
  library, the scripted finger, each page's own `[ui] page:` line): a
  page's rows on the glass in 24 ms, 47-50 ms after the tap that asked for
  it (its rows' renders, then the push); four taps a quarter of a second
  apart, four pages; an arrow held 2.5 s, 8 pages, each 40-57 ms after it
  was asked. With an MP3 decoding (the decoder is above the loop and cuts in):
  the rows on the glass in 31-57 ms (43 on average), 78-128 ms after the
  tap (about 100); the hold's pace as without (8 pages in 2.5 s, 12 in 4);
  the audio ring 1,416-1,439 ms in five readings through a 4 s hold (1,439
  before it), no underrun. Artists as Albums. A crisper turn with music
  would mean holding the decoder off for the push: an audio-side change,
  the owner's to ask for. `ListView` is 408 B (432 with the scrub's
  state), `ui::Ui` 9,560 B (9,608); IRAM, .data and .bss are as they were.
  **Until then the rail was a thumb to drag.** Every position of a scrub
  is a jump (the band drawn whole: 35-50 ms, 80-100 with an MP3 playing),
  so rows drawn under the finger trailed it: the owner's first UI issue of
  2026-11-27 ("janky", worst on Albums and Artists of a large library).
  Three cuts were made at it, each merged: the band a row a loop pass, the
  thumb between two rows (0.14.0: 16 bands and 38 thumbs a second for 6.6
  and 19; with an MP3 8.5 and 23 for 5.3 and 10); the thumb in every pass
  of a band (2026-11-29: 50 thumbs a second for 39); and a scrub's letter
  over the band (2026-11-29: the rows off the glass, a card with the
  letter the finger was at, the thumb 77-84 times a second, the rows back
  together 24 ms after a paused lift, with a slider's touch on the rail
  and a lift's smear put back). The owner's hand on the last: "feels a
  lot better", "it's not perfect, but it's good enough"; and the next
  day: "we should just remove the scroller. The letter picker gives the
  same functionality without any of the issues." Its rules (lib/core
  ScrubLetter, ScrubPacer and PixelZoom, `TouchRecognizer::slide()`,
  `listband::thumbFirst()`, the consoles' `uir`, `uirl` and `uim`) and
  their host tests went with it; the git history has them, the merge of
  its last cut their last state. What stays of that work: a frame drawn
  before the frame clock's deadline leaves the cadence
  (`FrameClock::drawn()`, test_ui_nav), which a code read of the letter's
  first cut had found. A
  press that only touches the list (a tap) doesn't hide the rail or the
  scrollbar. **A move is
  drawn in steps of at most 84 lines a frame** (the hardware scroll's
  one-hold step, `ListLayout::stepToward()`): only flings were capped, so a
  finger faster than ~2,500 px/s made a frame move more than that, a full
  redraw of 50-78 ms (1 motion in 5 on the device). Now the list trails such
  a finger by a frame or two (84 lines a frame: 6,000 px/s at a frame a
  refresh, 2,520 px/s at the 30 frames a second of before 0.14.0) and
  catches up as it slows; flings (2,000 px/s) are never held back, and
  jumps (a scroll to a row, the jump grid, a page's first frame) still draw at
  once. The rail and the scrollbar stay hidden until it has caught up.
  **The next row is rendered ahead** (`ListView::renderAhead()`): the
  device showed that the remaining long frames (35-90 ms, in most motions
  while an MP3 played) were not big steps but a single row's render
  stretched to 20-39 ms by the audio decoder, which runs above the loop, in
  the middle of it. So between frames, while a list moves and a row's time
  (as the last ones took) is left before the next frame, the row just past
  the edge it moves toward is rendered into the spare slot (5 rows show at
  most, 6 slots), and from a fast step the row after it (in the slot of the
  row leaving at the other edge, when none is spare); the frame that brings
  it on screen only pushes it. **While the list rests, the row above the
  band and the row below it** are rendered into its two spare slots
  (`renderNeighbours()`, only while no cover is asked for or being made):
  a swipe's first frame, which rendered a row or two itself (30-57 ms with
  an MP3 playing), only pushes. **Which sprite a row takes, which rows keep
  theirs and which is rendered next** are `lib/core/RowSlots`'s since
  2026-11-27, apart from the sprites and the clock (the first step of
  moving the list's decisions where a host test can hold them, nothing of
  what it does changed): `ListView` hands in its table, an item a sprite,
  and carries out what comes back. test_row_slots has each rule at its
  edges and the list's use of them frame by frame over the real scroll and
  scroll map: a fling at the cap renders every row between two frames and
  none in one (and a turn's first frame rendered the top row itself then,
  its sprite having gone to the second row ahead). The code as it stood was run against the new for 1.2 million
  random steps and agreed at every one, and the two builds ran the same
  scripted session on the owner's Core2 (the Artists list of its
  19,671-track card, nothing playing): a row rendered in 2,916-2,928 us on
  main and 2,922-2,931 on this, the band in place in 35.68-35.70 ms and
  35.77-35.81, a fling at the cap at 67.9-70.2 frames a second and
  68.5-69.4, the rail's scrub 49 bands in 3.18 s on both (a band
  51.1-51.3 ms), no frame over 35 ms on either. (How many frames and rows
  a scripted fling makes isn't repeatable between two runs of one build,
  so those counts say nothing here.) **A list a finger caught gets its row
  back** (2026-11-27, `rowslots::unheld()`). A fast fling's second row ahead
  takes the sprite of the row leaving at the other edge; a turn back brings
  that row's lines on in its first frame, and it was rendered there (a
  render the decoder can stretch to 20-39 ms). Now, from the Down that
  catches a moving list until the finger moves it or lifts
  (`ListView::grabbed_`), the list standing still and owing no frame, the
  row on screen that no sprite holds is rendered, into the sprite of the
  furthest row ahead: the rows on screen and one either side keep theirs,
  so a flick on the same way still finds its row. test_row_slots: a turn
  only pushes, a flick on after a catch only pushes, and a turn in the pass
  of the catch itself renders its row as before. A motion's report counts
  the rows its frames rendered themselves since (`[ui] scroll moves: ...;
  its frames rendered N of their rows themselves`: the number the look-ahead
  is there to keep at none), and on the owner's Core2 (the Albums list,
  1,761 albums of its 19,671-track card, nothing playing, both builds with
  the count, a fresh boot each) five flings each caught 0.4 s in and pulled
  back rendered 3, 1, 1, 1 and 1 rows in their frames before and 2, 0, 0, 0
  and 0 after (the first one's other two came at its start on both builds:
  the first motion after the rail's scrub, from the list's end); a fling
  caught and held, and one left to its rest, none on either. With an
  MP3 decoding the same five gave 10, 2, 4, 5 and 4 before and 2, 0, 10, 2
  and 4 after: there a fling at the cap leaves rows to its frames on both
  builds (the decoder takes the time between them), more of them than the
  turn's one, so those say nothing of the turn; they are the list's next
  cost to look at. Rows kept outside the band are forgotten when the playing
  track changes (they would hold the old mark); a cover that arrives is
  painted into the rows that hold its album (Covers, below). `ui` counts
  the rows rendered ahead.
  **What a pass does with the band, and when a move's hold begins** are
  `lib/core/ListFrames`'s since 2026-11-27 (the second step of moving the
  list's decisions where a host test can hold them; nothing of what it does
  changed). `ListView::update()` hands in what the pass finds (a `Pass`:
  the scroll, what is owed whole, the frame clock, the edge and the finger,
  the panel) and carries out `listframes::choose()`'s word: the rail off
  the glass while the list moves, a band's next row, a move on the panel's
  scan, a page of the rail's arrows, a band begun, a frame drawn now, a
  recount's stale item (until 2026-11-30 also the rail alone under a paced
  scrub). `scanFrame()` takes its timing from it in the
  order it always made it: `window()` (the refresh under way's, one frame a
  refresh), `behind()`, `shownInUs()` (where a list moving by itself is
  drawn), `start()` (now, at the window, or not in this pass) and `late()`;
  `renderAhead()` and `renderNeighbours()` their gates (`look()`,
  `rests()`). test_list_frames has each rule, and then the Core2's loop
  around a list pass by pass with a clock of its own: the real scroll, scan
  rule and sprites' rules, the frame clock and the loop's delay as ui/Ui
  keeps them, a model of what a row, a line on the bus and the rest of a
  pass cost (3 ms, 130 us, 1.2 ms), and one task above the loop that runs
  as the firmware's decoder does (a pass makes an MP3 frame, then rests a
  tick; with the ring full it rests 10 ms and looks again, so its passes
  come 20 and 30 ms apart by turns; the loop's own work waits for it, its
  sleep for a window and its hold don't). With the core to itself a fling
  at the cap is 203 frames at 70.1 a second, none a refresh and a half
  after the one before, no row rendered in a frame (the Core2: 199-208
  frames at 67-70, none of 117-145 apart, a row in a frame once in four
  flings).
  On the Core2 the build before and the build with the rules in lib/core
  ran one scripted session each (2026-11-27: four flings on Artists, the
  A-Z rail down Albums in 3 s, four flings caught and pulled back, the
  bench, all three again with an MP3 decoding, the stats' hub and two of
  its pages landing, the Queue) and came to the same, as near as two runs
  of one build do. MEASURED, before and after: the flings at 66.7-69.9 and
  67.8-69.8 frames a second, none of their 561 and 546 frames late, a row
  rendered in a frame once in each run's first fling and never after; the
  rail's scrub 48 bands in 3.18 s both times (a band 52.4 and 52.5 ms, the
  thumb drawn 121 and 122 times); the flings pulled back at 49.9-53.7 and
  51.5-53.8; a row rendered in 3.57 and 3.53 ms, the band in place in 37.8
  and 37.9, a move of 42 lines in 8.66 and 8.64. With the MP3: the flings
  at 53.0-54.8 and 54.2-56.2, 100 of 360 and 107 of 411 frames late, 18
  and 19 rows rendered in frames; pulled back, 35.4-39.7 and 38.2-40.3, 30
  of 55 and 28 of 56 late, 18 and 19 rows. The stats' pages staged the
  same rows in the same order. (Figures and log lines: no picture of the
  glass was compared.) One order is not the old one: a pass is read before
  the rail is taken off the glass, where the old code asked the rail's
  place after it. It shows only on a list that lost its A-Z rail under a
  finger resting on it, mid-scrub (a reload to a list without one): the
  rail alone, wiped and pushed again every pass there, now comes every
  other pass.
  **A list that moves by itself keeps away between two holds, and stays
  above the decoder from its waking to the next** (2026-11-27;
  `listframes::backAt()`, ui/PanelScan's `raise()`, `keep()` and
  `passEnded()`). Until then the loop was back below the decoder the moment
  a hold ended, and the pass that plans the next frame (the finger read,
  the choice, the plan: a millisecond or two of the loop's own work) ran
  when the decoder let it. A pass of the decoder in that stretch left the
  plan made after its window: the frame drawn at once, late, or a refresh
  gone without one. MEASURED on the Core2 with an MP3 decoding
  (2026-11-27, eight flings): 53-56 frames a second where an idle core
  gives 67-70, 34-38 in a hundred of a fling's frames late, 21-31 in a
  hundred a refresh and a half after the one before, 26-43 ms at the
  worst. The model says the same of a decoder that keeps the core 14 ms a
  pass (55.4 a second, 38 late, 30 apart, 37 ms). Of the decoder's own 9.4
  ms a pass (an MP3's 36 % of the core) it says 66.9 a second and 11 late:
  what the other 4.6 ms are on the Core2 is not known (the pump beside the
  decoder, the card's reads, or a loop that costs more than the model's).
  (The model of the slice before put the cost down to the look-ahead
  finding no time for its row. It stamped a frame's deadline from the
  hold's end, where ui/Ui stamps it from the pass's start, and its decoder
  ran at a steady pace. With both put right a frame has a row to render
  itself 0 to 7 times a fling, as on the Core2, and it is the plan that
  comes late.)
  Now, after a coasting list's hold and still above the decoder: the row
  its next frame brings on is rendered (`renderAhead()`: nothing cuts into
  it there, so what it took is what a row costs); the loop sleeps to 3 ms
  (`kBackUs`) before the next refresh's window opens, which is the
  decoder's turn (`ScanSync::opensUs()` from this frame's own showing: by
  the scan as read, so a frame drawn late says the same as one in its
  window); and it keeps the hold's priority through the pass that
  follows, up to that window's hold. The finger is read in that pass, a
  moment before the frame it stops; it was read just after the frame
  before. A boost kept is given back at the end of the first pass that
  draws no such frame (`passEnded()`, on every way out of `Ui::loop()`),
  and at once by a pass whose choice is anything but a move on the scan:
  the loop is never above the decoder for more than one pass without a
  coasting list's frame (the model's every fling asserts it). `uik0` /
  `uik1` put a coasting list as before / so, to compare the two on one
  build. No state added: the flags are bits in the two bytes PanelScan's
  two bools took (ListView 432 B, ui::Ui 9,520 B, IRAM, .data and .bss as
  they were).
  In the model it gives 68.6-69.5 frames a second under a decoder of 9.4,
  12 and 14 ms a pass, none a refresh and a half after the one before, 3-4
  in a hundred late (a motion's first frames, as with nothing playing), no
  row left to a frame; and it costs the decoder: the loop above it 19 in a
  hundred of a fling's time (25 with a pass of 2 ms; its holds alone were
  7), a pass of its own stretched to 27-37 ms by the clock, the ring 20 to
  40 ms less full at its worst moment.
  MEASURED on the Core2 (2026-11-27, one build, `uik0` and `uik1` by
  turns, eight flings each with an MP3 decoding in silent test mode;
  the rule then allowed whenever the governor had nothing to say):

  | A fling, an MP3 decoding | as before (`uik0`) | kept away (`uik1`) |
  |---|---|---|
  | Frames a second | 49.0-56.5 (54.6) | 63.7-66.8 (65.5) |
  | Moves begun late | 389 of 1,104 (35 in a hundred) | 117 of 1,524 (8) |
  | Frames a refresh and a half after the one before | 199 of 735 (27 in a hundred) | 8 of 1,055 (under 1) |
  | ... the longest wait | 28-55 ms | 15-28 ms |
  | Rows a frame rendered itself | 1-9 a fling (37) | 0-2 (9) |
  | The ring at its lowest | 1,416 ms | 1,271-1,375 ms |
  | Underruns; the governor | none; normal | none; normal |
  | The decoder's longest pass, by the clock | 29 ms | 41-83 ms |

  So the plan's lateness was the cost, and the rule takes it away. It took
  more from the decoder than the model said: a fling's first frames catch
  up with a fast finger in steps of two rows (11 ms on the bus, rows to
  render), which leave no time to be away, and the loop was above the
  decoder for all of it (the model, with the list 130 px behind at the
  start: 66 ms for the decoder's pass, the Core2 57-83 ms). And with
  nothing playing, where the rule has nothing to give, a list moving down
  (whose window at speed is 1.6 ms wide, where one moving up has 3.8)
  began 26 of 401 frames late for 7 of 282 before it (moving up: 16 of 404
  for 14 of 404): the loop comes back 3 ms before a window, where it used
  to be asleep for it long before.
  **So it is allowed** (`listframes::keepAllowed()`, the Ui's word to
  `allowKeep()` each pass) only while a track plays and its ring has
  filled, the scroll governor has nothing to say, and the ring holds its
  guard (`kKeepRingMs`: 1.2 s of its 1.42 then; 1,050 ms since the sixth
  session, below) or more: with nothing playing the list is as it was,
  and what the rule may take from the ring ends above the governor's first
  step (300 ms above it then, 150 now), so a list never comes to the
  governor's fewer frames by it.
  MEASURED so (the second session, 2026-11-27, a build with the lead and
  a least time away set from the console). With nothing playing `uik1` is
  `uik0` again (26 of 704 moves late for 26 of 739). With the MP3, four
  flings a setting: as before 54.6-54.9 frames a second, 35-37 in a
  hundred late, 28-31 apart; kept away with a lead of 3, 4.5 and 6 ms the
  same as one another (64.3-64.9 a second, 8 late, under 1 apart, the ring
  1,265-1,404 ms at its lowest): the lead is not what the last late
  frames wait on, and it stays 3 ms. Twelve flings one after another, 1.6
  s apart: 54.0 a second and 33 in a hundred apart as before; 67.1 and 4
  of 1,272 apart kept away, the ring 1,236 ms at its lowest, no underrun,
  the governor never out of its normal level.
  **NOT FIT TO SHIP AS IT STANDS: the catch.** A fling caught by a finger
  0.4 s in and pulled back (four each way): the frames no longer come a
  refresh and a half apart (0 of 76 for 24 of 59), but the pass in which
  the finger lands took 39, 39, 52 and 88 ms under the rule, where none
  took 35 before it. The boost is given back at the catch (the choice is
  no longer a move on the scan), and the decoder, 35 to 150 ms of audio
  behind by then, takes the core until its ring is full again: the list
  does not follow the finger for that long, at the very moment a quick
  turn asks it to. What the rule lets the decoder fall behind by is paid
  back when the loop next needs the core, so it must be next to nothing:
  a ring guard at 1.2 s keeps the audio safe and not the turn.
  MEASURED (the third session, 2026-11-28: four flings and five catches a
  setting, the ring's least level and a least time away set from the
  console, the catch timed from the finger's landing):

  | An MP3 decoding | A fling: frames a second; apart | The ring at its lowest | The pass the finger lands in ends after (median; most) |
  |---|---|---|---|
  | As before (`uik0`), twice | 54.6, 53.6; 28-30 in a hundred | 1,416 ms | 2-3 ms; 15, 23 ms |
  | Kept away, the ring 1,200 ms | 65.5; under 1 | 1,306-1,399 | 42 ms; 104 ms |
  | ... 1,364 ms | 64.1; 2 | 1,340-1,399 | 37 ms; 48 ms |
  | ... 1,390 ms | 63.5; 3.5 | 1,369-1,387 | 26 ms; 33 ms |
  | ... 1,200 ms, away 1 ms at least | 63.4; 4 | 1,323-1,399 | 31 ms; 44 ms |
  | ... 1,390 ms, away 1 ms at least | 63.6; 4 | 1,381-1,393 | 23 ms; 25 ms |

  (The first frame after the landing comes 45-55 ms after it either way,
  as before: the scripted finger takes that long to move past a smear. A
  quick hand is past it sooner, and waits out the pass.) So the debt can
  be held to a frame, and the catch's pass to 23 ms: but not to the 2-3
  ms it takes with no rule, because a decoder that runs in the loop's
  sleeps always has a pass under way and one waiting when the boost is
  given back. With no rule the pass is that long one time in three (a
  decoder's pass under way: 15 and 23 ms at the most); with the rule held
  short it is that long every time.
  **So a finger on the list's rows holds the boost too, for the whole of
  its gesture** (2026-11-28, the owner's call among: ship it held short,
  this, or leave the list as it was; `listframes::fingerHolds()`,
  `longDraw()`, `awayAfter()`). `ListView::update()` raises the loop and
  keeps the boost in every pass with a finger on the rows, a frame in it
  or none, so nothing is given back at the catch and the decoder is paid
  in the gaps of the drag: the loop's own delay between two passes, and
  its time away after each frame under the finger (as after a coasting
  list's: the finger is then read on the loop's return, a moment before
  the frame that follows it; a finger that has caught the list and not
  moved it yet is read every pass, for its first move is the turn). A
  band or one of its rows, a page of the rail's arrows, a frame drawn
  whole, a recount's item are drawn below the decoder whoever holds the
  boost (tens of milliseconds some of them), and the next pass takes it
  again. Not a finger on the rail's buttons: nothing moves under it. The same guards: a track
  playing with its ring filled, the governor at its normal level, the ring
  at its guard or over (which is for the audio alone again: there is no
  catch to pay at).
  In the model (a fling caught 0.3 s in by a swipe the other way, 45
  places, a decoder of 14 ms a pass): from the landing to the first move
  drawn under the finger 15.4 ms as it was (31 at the most), 20.7 (42)
  with the boost given back at the catch, 12.8 (18.6) held through it; the
  flings either side none a refresh and a half apart for 35 in a hundred.
  And a list dragged 300 px in 0.6 s from rest: 65 in a hundred of its
  frames a refresh and a half apart as it was (the pass that reads the
  finger waits for the decoder), none with the finger holding the boost;
  the decoder's longest pass 27 ms by the clock, the ring 18 ms less full
  at the worst (34 and 23 before a finger's still passes were away:
  below).
  MEASURED on the Core2 (the fourth session, 2026-11-28: one build, `uik0`
  and `uik1` by turns, two rounds each with an MP3 decoding in silent test
  mode; the scripted finger rests 30 ms where it lands before it moves,
  and a catch's times are from its landing):

  | An MP3 decoding | as before (`uik0`) | the whole gesture (`uik1`) |
  |---|---|---|
  | Eight flings: frames a second; begun late; a refresh and a half apart | 54.7; 441 of 1,227 (36 in a hundred); 246 of 823 (30) | 65.7; 122 of 1,517 (8); 3 of 1,042 (under 1) |
  | Twenty catches (ten by a swipe back, ten pulled back slowly): the pass the finger lands in ends after (median; most) | 2.6 ms; 23 ms (8 of the 20 over 5 ms) | 5.4 ms; 6.5 ms |
  | The ten swipes back: the first frame after the landing (median; most) | 47 ms; 59 ms | 43 ms; 55 ms |
  | ... the frames of those ten turns: begun late; a refresh and a half apart | 290 of 536 (54 in a hundred); 176 of 419 (42) | 177 of 904 (20); 19 of 634 (3) |
  | Eight drags of 100 px in 0.7 s, from rest: frames; begun late | 333; 125 (38 in a hundred) | 386; 31 (8) |
  | Four drags of 120 px in 1.5 s, from rest: frames a drag; begun late | 77-81; 120 of 313 (38 in a hundred) | 97-99; 10 of 392 (3) |
  | The ring at its lowest | 1,416 ms | 1,259-1,381 ms |
  | Underruns; the governor | none; normal | none; normal |
  | The decoder's longest pass, by the clock | 29-30 ms | 66-106 ms |

  Twelve flings 1.6 s apart under `uik1`: 66.6 frames a second, 3 of 1,273
  a refresh and a half apart, the ring 1,265 ms at its lowest. So nothing
  is paid at the catch any more: its pass is 4 to 7 ms every time (2 ms and
  what fits the row a caught list gets in that pass, `Look::Unheld`: not
  checked by itself), where it was 23 to 104 ms with the boost given back
  there, and with no rule 2 or 3 ms but 5 to 23 two times in five. The
  swipe back is drawn no later than it was, a drag has its frame at every
  refresh, and the flings are as the rule first made them. (The first
  frame's figure under `uik1` was read after the row rendered behind its
  hold, 3 ms at the most. Pulled back slowly it was read after the loop's
  time away too, 55-56 ms for 47, and says nothing: the fifth session's
  build times the hold itself, from the finger's first move.)
  **A finger that rests held the decoder off.** In the drags the decoder's
  longest pass was 57 to 106 ms by the clock (30 as before) and the ring
  70 to 140 ms less full, though a drag's frames leave the decoder more
  time than a fling's. The scripted drag is at rest 30 ms where it lands,
  the 84 to 150 ms it takes to cross the slop, and 150 ms where it ends:
  passes with a finger on the rows and nothing to draw, the boost held,
  each ending at once and the next a tick after it. Of that tick the
  decoder has what the pass left: a tenth of the core here (9.4 ms of work
  in 79 to 106). No underrun came of it and the ring never neared its
  guard (the scripted fingers rest no longer than that), but a finger
  resting a third of a second on the list would bring the ring to 1.2 s,
  the boost would be given back there and the decoder paid at once: the
  catch's stall again, under a finger. The model's pass cost 1.2 ms, which
  leaves the decoder 0.8 ms of each 2: with a pass of 0.9, 1.8 or 1.9 ms
  it says what the Core2 did (the decoder's pass 93 to 187 ms in the
  scripted long drag; the ring at its guard within 0.6 s of a finger
  resting on a list it caught, and the swipe that follows drawn 26 to 48
  ms after its first move where it takes 4).
  **So a pass above the decoder for a finger that draws nothing is away 3
  ms before it ends** (`kStillUs`, `stillUntil()`;
  `ListView::restStill()`), the boost kept: the decoder has three fifths
  of the core or more whatever a pass costs, and the finger is read every
  5 ms. A move that waits for its window (`start()`'s comeBack) is away to
  3 ms before the window opens, and no longer than a still pass
  (`comeBackAt()`: a finger that speeds up has a longer step by then,
  whose window opens sooner). A list just caught is still read every pass,
  for its first move is the turn: for 50 ms from its last frame
  (`kTurnUs`, `stillAway()`); rested on longer, its passes are away like
  any other's. In the model, for a pass of 0.9 to 2.4 ms and a decoder of
  9.4 or 14 ms: the scripted long drag stretches the decoder's pass to
  21-34 ms (the ring 1,379 ms or over); a finger 0.6 s at rest on a list
  it caught never brings the ring to its guard (1,313 ms or over), and the
  swipe after it is drawn 2 to 3 ms after its first move (9 at the most);
  the turn is as it was built (12.8 ms, 18.6 at the most).
  MEASURED on the Core2 (the fifth session, 2026-11-28: the fourth's
  script on that build, two rounds each way; its `[ui] catch:` line times
  the first move read after a landing and that move's hold, and a
  `[ui] keep:` line would say the ring's guard had taken the rule away):

  | An MP3 decoding | as before (`uik0`) | the whole gesture, a still pass away (`uik1`) |
  |---|---|---|
  | Eight flings: frames a second; begun late; a refresh and a half apart | 54.7; 432 of 1,226 (35 in a hundred); 249 of 819 (30) | 65.2; 115 of 1,493 (8); 8 of 1,009 (under 1) |
  | Ten swipes back: the first move's hold begins, from the landing (median; most) | 45.1 ms; 49.7 ms | 35.8 ms; 43.0 ms |
  | ... that move read, from the landing (median; most) | 32.9 ms; 43.0 ms | 33.2 ms; 35.2 ms |
  | ... from the read to the hold (median; most) | 4.9 ms; 17.3 ms | 2.1 ms; 8.4 ms |
  | ... the frames of those ten turns: begun late; a refresh and a half apart | 311 of 652 (48 in a hundred); 183 of 480 (38) | 155 of 721 (21); 17 of 554 (3) |
  | Ten lists pulled back slowly: the first move's hold begins (median; most) | 47.2 ms; 55.0 ms | 45.3 ms; 52.7 ms |
  | Twenty catches: the pass the finger lands in ends after (median; most) | 2.3 ms; 15.5 ms (6 of the 20 over 5 ms) | 5.5 ms; 6.3 ms |
  | Eight drags of 100 px in 0.7 s, from rest: frames a drag; begun late | 37-42; 147 of 315 (47 in a hundred) | 49-52; 29 of 411 (7) |
  | Four drags of 120 px in 1.5 s, from rest: frames a drag; begun late | 71-78; 132 of 297 (44 in a hundred) | 99-101; 15 of 401 (4) |
  | ... the ring at its lowest in the drags; the decoder's longest pass there | 1,416 ms; 30 ms | 1,393-1,416 ms; 37-45 ms |
  | The ring at its lowest, any gesture | 1,416 ms | 1,213 ms (a swipe back) |
  | The decoder's longest pass, any gesture | 30 ms | 123 ms (a swipe back) |
  | Underruns; the governor; the guard taking the rule away | none; normal; no rule | none; normal; never |

  (The scripted finger is past the smear 31.4 ms after it lands for a
  swipe, 41.3 ms pulled slowly: that much of each "from the landing" is
  its own.) So a finger at rest no longer holds the decoder off: a drag
  from rest leaves the ring full (1,393 ms or over, where it was 1,277 to
  1,346) and stretches a decoder's pass to 37-45 ms (57-106), with a frame
  at every refresh as before. And the turn itself, timed at last: the
  swipe back is drawn 9 ms sooner than with no rule (7 at the worst), its
  move read within 4 ms where a decoder's pass kept it 10 ms three times
  in ten. Twelve flings 1.6 s apart: 66.5 frames a second, 7 of 1,261 a
  refresh and a half apart, the ring 1,277 ms at its lowest.
  **What still takes from the decoder is the chase.** A list catching up
  with a fast swipe moves in steps of two rows, frames back to back with
  rows to render in them and no time to be away: 66 to 86 ms without the
  decoder at a fling's start (the fourth and fifth sessions), and up to
  123 ms at a swipe back, where the rows the other way were not rendered
  ahead. A fling and a swipe back 0.35 s into it are two chases: the ring
  was at 1,213 to 1,358 ms at its lowest in those turns (1,259 to 1,364 in
  the fourth session), lowest where the fling back ran on (1,213 to 1,323
  in the seven such turns of the two sessions): one turn of twenty came
  within 13 ms of the guard. NOT MEASURED: two swipes back one after
  another, which by these figures would reach the guard; and what the
  guard's taking the rule away in the middle of a gesture does to its
  frames in this build (the decoder is then owed some 220 ms of audio, 80
  ms of the core: with the boost given back at a catch, and 35 to 150 ms
  owed, the pass it fell in took 39 to 104 ms). Left to the owner then:
  the guard at 1.2 s (`kKeepRingMs`) was about what one quick turn takes.
  A lower one (the ring is 1.42 s, the governor's first step 900 ms) gives
  the rule room for two; or the rule could give way by halves below it
  (a frame every other refresh, the decoder paid between) and not at
  once.
  MEASURED on the Core2 (the sixth session, 2026-11-28, the same build:
  eight double turns, three flings 0.35 s apart each the other way, and
  six triple turns, four flings 0.25 s apart, a setting; the guard set
  from the console, `uikr<ms>` on the measuring build):

  | An MP3 decoding | as before (`uik0`) | the rule, the guard 1,200 ms | the rule, the guard 1,050 ms |
  |---|---|---|---|
  | Double turns: frames a second; begun late; a refresh and a half apart | 51.7; 641 of 1,482 (43 in a hundred); 368 of 1,015 (36) | 60.9; 263 of 1,779 (15); 29 of 1,231 (2) | 61.4; 261 of 1,825 (14); 32 of 1,262 (3) |
  | ... the longest wait between two of a fling's frames | 38-49 ms a gesture | 23-28 ms, and 114 ms once | 22-28 ms |
  | ... the first move's hold after a landing (16 of them: median; most) | 37.2 ms; 67.2 ms | 34.8 ms; 101.4 ms | 34.4 ms; 40.7 ms |
  | ... the ring at its lowest; the guard taking the rule away | 1,416 ms; no rule | 1,178-1,288 ms; 3 times in the 8 | 1,166-1,277 ms; never |
  | Triple turns: frames a second; begun late; a refresh and a half apart | 50.9; 471 of 1,066 (44 in a hundred); 244 of 685 (36) | 59.7; 233 of 1,343 (17); 28 of 898 (3) | 59.2; 262 of 1,351 (19); 39 of 897 (4) |
  | ... the first move's hold after a landing (18: median; most) | 42.0 ms; 48.7 ms | 34.4 ms; 38.7 ms | 36.5 ms; 40.9 ms |
  | ... the ring at its lowest; the guard taking the rule away | 1,416 ms; no rule | 1,230-1,294 ms; never | 1,166-1,300 ms; never |
  | Underruns; the governor | none; normal | none; normal | none; normal |
  | The decoder's longest pass | 30-31 ms | 108-136 ms | 95-161 ms |

  So two swipes back do reach the guard at 1.2 s, three times in eight,
  and what its taking the rule away costs is a stall: a turn's first move
  drawn 101 ms after its landing where it takes 34 (read 30 ms late, held
  40 ms after that), a pass of 78 ms that drew nothing, two of a fling's
  frames 114 ms apart. That is twice the longest wait the list has with no
  rule (51 ms; 67 for a turn), at the moment a quick scroll back and forth
  is at its busiest. With the guard at 1,050 ms the same gestures never
  reached it: the ring was 1,166 ms at its lowest (twice in the fourteen),
  the frames those of a single turn, no wait over 28 ms. NOT MEASURED: a
  longer run of swipes back and forth than four; and none of the six
  sessions played over Bluetooth (the speaker's path, in silent test
  mode).
  **So the guard is 1,050 ms** (`kKeepRingMs`; the owner's call,
  2026-11-28: it is the floor of the audio's ring while a list is flung
  about, 150 ms above the governor's first step). What reaches it still
  stalls as measured at 1.2 s: giving way by halves below it, a frame
  every other refresh and the decoder paid between, is not built. The
  measuring code (`uikr<ms>`, the `[ui] catch:` and `[ui] keep:` lines)
  is not in the tree.
  RUN on the Core2 so (the seventh session, 2026-11-28: that build, the
  guard its constant, the rule on by itself against `uik0`, an MP3
  decoding in silent test mode):

  | An MP3 decoding | as before (`uik0`) | the rule as built |
  |---|---|---|
  | Four flings: frames a second; begun late; a refresh and a half apart | 55.5; 180 of 518 (35 in a hundred); 96 of 353 (27) | 65.2; 50 of 705 (7); 4 of 471 (under 1) |
  | Double turns (four; eight): frames a second; begun late; apart | 52.6; 308 of 755 (41 in a hundred); 159 of 512 (31) | 62.1; 252 of 1,845 (14); 26 of 1,289 (2) |
  | ... the longest wait between two of a fling's frames | 35-43 ms a gesture | 21-28 ms |
  | ... the ring at its lowest | 1,416 ms | 1,201-1,271 ms: the guard never reached |
  | Four drags of 100 px in 0.7 s: frames a drag; begun late | 39-43; 64 of 165 (39 in a hundred) | 49-51; 18 of 202 (9) |
  | Two drags of 120 px in 1.5 s: frames a drag; begun late | 75-81; 59 of 156 (38 in a hundred) | 100-101; 7 of 201 (3) |
  | ... the ring at its lowest in the drags | 1,416 ms | 1,387-1,410 ms |
  | The decoder's longest pass: flings; turns; drags | 30 ms | 41; 118; 46-48 ms |
  | Underruns; the governor | none; normal | none; normal |
  **The speaker's own task was under the rule too** (2026-12-01: the
  owner heard the speaker stutter while flinging the Artists list about
  with a track playing). The speaker's path has two tasks on this core:
  the pump (3, level with the loop's hold) and M5.Speaker's own, which
  mixes each queued buffer into the I2S's DMA and was at M5Unified's
  default, 2: under the hold, beside the decoder. The DMA holds 8 buffers
  of 256 frames, 46.4 ms, and plays silence when it runs dry (its
  auto-clear). A hold by itself is 12 ms at the most. But a list that
  moves keeps the loop at the hold's priority from one frame to the next,
  and through a run of fast flings, whose frames come back to back, that
  is seconds in which the decoder and M5.Speaker's task have the loop's
  sleeps alone, and share them. The decoder has its ring (1.42 s) and the
  rule its guard on that ring; M5.Speaker's task had 46 ms and nothing
  that watched it. UI-SPIKE.md's round 2 had said it of a loop raised to
  3 ("would starve M5.Speaker's task during every frame"). The hold's 12
  ms did not; and the rule's seven sessions ran in silent test mode (the
  speaker's path at volume 0, nobody to hear it) and counted the ring's
  underruns, of which there were none: the ring was full.
  MEASURED on the Core2 (2026-12-01 and 2026-12-03, on a build that timed
  each buffer's release in M5.Speaker's task: 1,024 frames, 23.2 ms apart
  when nothing holds the task off. An MP3 on the speaker at 240 MHz,
  bursts of fast flings by the owner's hand, a new fling every quarter of
  a second or so, on Artists and, the last burst of the second day, on
  Albums (by the taps in its log). The second day's build had
  M5.Speaker's task at 4 and nothing else changed):

  | Fast flings, an MP3 on the speaker | M5.Speaker's task at 2 (2026-12-01) | at 4 (2026-12-03) |
  |---|---|---|
  | The bursts | three, 16.4 s in all | four, 22.7 s |
  | Buffers released; what an even pace gives | 684; 706 | 984; 976 |
  | ... the longest wait for one after another | 89-113 ms a burst | 23.3 ms |
  | ... later than the DMA holds (46.4 ms); later than that and a buffer (69.7 ms: the DMA dry for sure) | 28; 10 | none |
  | ... with no list moving, the longest wait | 25-26 ms | 23.3-23.5 ms |
  | The loop at the hold's priority with no sleep: the longest stretch; of a burst's time in all | 24-31 ms; not counted | 25-33 ms; 44-58 in a hundred |
  | The ring at its lowest; underruns; the governor | 1,114-1,219 ms; none; normal | 1,027-1,207 ms; none; normal |
  | Frames a second; moves begun late | 51.5; 281 of 844 (33 in a hundred) | 54.5; 310 of 1,234 (25) |
  | The longest wait between two of a fling's frames | 24-28 ms a burst | 27 ms in the burst that stayed above the guard; 90, 183 and 268 ms in the three that reached it |
  | The decoder's longest pass | 201 ms | 236 ms |

  At 2, 22 buffers fewer than the pace gives: half a second of silence in
  the 16.4 s (a wait of 113 ms is 67 ms of it or more) and the music that
  much later, with no underrun counted and the governor at its normal
  level throughout. At 4 (`SpeakerSink::kMixerPriority`) no buffer was
  late in the bursts, nor in the 2 min 17 s that the track and the next
  one played (5,913 buffers, 23.5 ms apart at the most, the change of
  track among them), and there was nothing to hear (the owner's ear). The
  task preempts the loop and the pump now, as it preempts its callers in
  any M5Unified sketch (which plays from the loop, at 1): 256 frames
  mixed and written each time the I2S has room, every 5.8 ms. What that
  takes from a hold is NOT MEASURED by itself: the list's frames came no
  later, and the two days' flings were not the same ones, so the figures
  say no more than that. Outside the bursts the loop was at the hold's
  priority with no sleep for 59 ms once on the first day and 78 ms once
  on the second (not traced to what drew; a page put in place whole is
  the likely one): longer than the DMA holds by themselves. `main.cpp`
  stops the build if M5.Speaker's task is not above `ui::kHoldPriority`,
  or the pump is under it.
  **And the guard is reached now.** The ring was under 1,050 ms in three
  of the second day's four bursts (3.0, 4.3 and 11.2 s long: 1,033, 1,039
  and 1,027 ms at its lowest; the fourth, 4.2 s, kept 157 ms above it),
  where the first day's had kept 64 ms or more above it and the sixth and
  seventh sessions never came to it. In each of the three a fling's
  frames came 90, 183 and 268 ms apart at the most: the stall measured
  with the guard at 1.2 s, above. By reading, NOT MEASURED by a
  like-for-like run: a starved M5.Speaker's task took its buffers late,
  so the pump took less from the ring, 22 buffers in the first day's 16.4
  s: 0.5 s of audio, more than the ring's whole margin above the guard
  (0.37 s). Every session before had that task starved the same way, in
  silent test mode: their ring emptied slower than a speaker that plays
  everything empties it, and "never reached" was measured so. With a
  track on the speaker, then, a long run of fast flings comes to the
  guard, and the list stalls there for a tenth to a quarter of a second
  while the decoder takes what it is owed; the sound goes on. Left to the
  owner: the guard's level, giving way by halves below it (not built,
  above), or what the decoder has of a boost that is kept. NOT MEASURED:
  Bluetooth (its callback is on the other core and takes from the ring at
  its own pace: none of the rule's sessions played over it either), the
  rail's page buttons with a track on the speaker (five pages since, for
  the speaker's pace alone: below), a switch of output or the volume
  keys in the middle of a fling. The trial's measuring code
  (`audio/StutterTrace.h`, the `[ui] scroll audio:` and `[stats]
  speaker:` lines) is not in the tree. Its count of late buffers is, as
  `lib/core/SpeakerPace` (`spk_late=` and `spk_wait=` in the status line,
  `speaker n late of m` in a motion's: "What the stats line can say about
  a stutter", above), so that the next task put under the hold, or the
  next thing that holds the speaker off, shows in a log and not first in
  the owner's ear. It times fewer releases than the trial did, which
  timed every one but the first after the pump was idle: only a full
  buffer queued behind a full one with no wait for audio between, so a
  seek or a track's end inside a window is no late buffer. The figures
  above are the trial's. MEASURED on the Core2 with the count itself
  (2026-12-03, a run by the owner's hand on this build: FLAC and MP3
  tracks on the speaker at 30 to 90 in a hundred, flings on the Queue
  and on a list of the Library's): `spk_late=0` in all ten status lines
  with a track playing and `spk_wait=` 23.3 or 23.4 ms in each, 0.0 from
  the first whole window paused; in the six motions, 22.9 s in all, none
  late of 984 buffers timed, 23.3 ms apart at the most, where an even
  pace gives 985 (each motion's count is its length at that pace to
  within three buffers: in steady play none goes untimed). In the same
  run, with no late buffer and no longer wait in the windows that held
  them: the start from a resume point, three skips, a jump in the queue
  and the pause, which the rule leaves untimed; twelve clicks of the
  volume keys, seven changes of tab and 29 passes of the loop longer
  than the DMA holds (398 ms the longest); and five pages of the A-Z
  rail's arrows, their first with a track on the speaker (23.4 ms at the
  most in the status window around them). The ring was at the guard
  again in the three long bursts (1,050, 1,044 and 1,033 ms at its
  lowest; under it, a fling's frames came 275 and 168 ms apart at the
  most). NOT MEASURED: a late buffer on the device (that the count trips
  there would take a build with M5.Speaker's task back at 2;
  `test_speaker_pace` holds the rule), and the two lines with Bluetooth
  the output (nothing is timed then, by the code).
  **What a finger does to a list** is `lib/core/ListTouch`'s since
  2026-11-28 (the third step of moving the list's decisions where a host
  test can hold them; nothing of what it does changed). `ListView` holds a
  `listtouch::State` (what is drawn pressed and its button, the item under
  a Down on a still list, where the finger is, whether it moved the list
  or caught it moving) and `onEvent()` hands each of the glass's events to
  `listtouch::onEvent()` with the layout, the scroll and a `Host` of the
  list's own (`ListView::TouchHost`): what the list and its source say (the
  item under the finger, whether a row can be pressed, is inert or has a
  hold, a bar's buttons, the empty state's), what the list draws (an item
  forgotten and pushed where it shows, the empty state, a button of the
  rail) and what the source does (a tap, a bar's action, a hold). The
  rules are the ones `onEvent()`, `setPressed()`, `tapItem()` and
  `buttonAt()` had, in their order: a Down on the A-Z rail scrubs, and its
  tap opens the jump grid (so until 2026-11-30: the rail's three buttons
  have rules of their own since, in the list's section above); one that stops a moving list takes hold of it
  and is on nothing; one on a list standing still presses what is under it
  (a row whole, a bar's button, the source's own row), unless that is a
  divider or an inert row; a drag lifts the press and moves the list; a
  tap acts on what was pressed, the lead row's press lifted unpushed; a
  hold acts on a row that has one; a list with nothing in it has its empty
  state's buttons. A recount's rule for a press under it went with them
  (`pressKept()`, `recounted()`).
  test_list_touch (16 cases) has each rule on a list of the test's own (the
  real layout and scroll, a source that says what each row is, a record of
  what the rules had it do), and then the rules against the code as it was
  in ListView, line for line: 120,000 events on 400 lists of every shape,
  the glass's events in orders a finger gives and orders it never does,
  the list flung, its frame behind, its page changing under a tap; the
  same 30,320 things done in the same order, the same touch and the same
  scroll after every event. (Nine mistakes planted in the rules one at a
  time were each caught.) No state added: the touch's eight fields are the
  State's (24 bytes; with the three bools beside it the 28 they took),
  ListView 432 B and ui::Ui 9,520 B as before, IRAM, .data and .bss
  main's; the image is 1.5 KB larger (the host's table of calls).
  On the Core2 (2026-11-28): the code before it and this, one scripted
  session each in silent test mode, no row tapped, nothing in it moving
  the player's place: four flings on Artists, the A-Z rail down Albums in
  3 s, four flings caught and pulled back, the bench, the flings and the
  catches again with an MP3 decoding, the stats' hub and two of its pages
  landing, the Queue's flings. The two came to the same, as near as two
  runs of one build do: the flings at 67.8-68.5 and 67.5-68.3 frames a
  second (none of their 563 and 582 frames a refresh and a half apart),
  the rail's scrub 48 bands in 3.18 s both times (the thumb drawn 116 and
  121 times), the flings pulled back at 51.0-53.3 and 51.3-53.9; with the
  MP3 65.6 and 65.4 a second (1 of 500 and 4 of 502 apart), pulled back
  48.0 and 48.3; the Queue's fling 70.0 and 69.7. And the pictures put in
  place, which is where a press shows and lifts (`uiw`'s count after each
  phase): 8 for the four flings on Artists both times (four presses, each
  lifted at once as its drag began), 7 in the scrub, 24 in the catches, 8
  in the stats' pages, 4 in the Queue's two flings, the same; with the MP3
  15 and 16, then 22 and 23: the lifts the same four, the one more a
  cover's (with a decoder running the lists come to rest elsewhere: 64
  covers stored over the session for 68). main was put back after it, the
  queue and the resume point as found; no one pressed anything on the
  device in either session. Not sent to the owner's device: a tap and a
  hold on a row (they act). Those rules are the host tests' word, and a
  hand's.
  **A band's rows, and what a recount owes the glass**, are lib/core's
  since 2026-11-28 as well (`lib/core/ListBand` and `ListStage`: the
  fourth step, and the last of the list's own decisions; nothing of what it
  does changed). `ListView::startBand()` hands the scroll map's plan to
  `listband::begin()`, and `bandStep()` draws what `piece()` says (from the
  band's line to the end of that line's row, or of the span: the band's
  foot, or the GRAM's wrap) and asks `drawn()` whether it was the last;
  (its `thumbFirst()`, `railRow()` and `letterTicks()`, the thumb and the
  letter of the A-Z rail's scrub, went with the scrub on 2026-11-30).
  `recountStaged()` has what it owes from `liststage::recount()` (what a
  recount before it still owed stays owed where it is still on screen,
  joined to what this one makes stale; a band owed and not begun owes
  every position on screen; a list the source's empty state covers owes no
  position) and `stageStep()` its order from `take()`: the lead item, the
  positions top first, the empty line. The staging's five fields stay
  where ListView had room for them (its size is pinned): `owed()` hands
  them to the rules and `setOwed()` takes them back.
  test_list_band (9 cases): a band a row a pass and across the wrap, over
  the real scroll map; the thumb's rule; the letter; the order a recount
  is paid in; a recount over one unpaid; the lead item's sprite; then the
  rules against the code as it was in ListView: 20,000 bands at every
  address the panel can stand at (115,125 pieces, 19,888 of the bands in
  two spans), piece for piece, and 200,000 recounts over whatever the ones
  before left owed, each paid off for a few passes (147,683 items), the
  fields the same after every step. (Twelve mistakes planted in the rules
  one at a time were each caught.) ListView 432 B and ui::Ui 9,520 B as
  before, IRAM, .data and .bss main's; the image is no larger.
  On the Core2 (2026-11-28): the code before it and this, the touch's
  comparison's session on each. The two came to the same. The rail's
  scrub, which is the band a row a pass and the letter: 48 bands in 3.19
  and 3.18 s (a band 52.7 and 52.8 ms, the thumb drawn 118 and 117 times),
  7 pictures put in place both times. The stats' hub and a shelf landing,
  which is the staging: the same items staged in the same order (the hub's
  four rows; the shelf's tray, its top bar, its rows 1 and 2), 8 pictures
  both times. The flings and the catches as near as two runs of one build
  are (68.8 and 68.1 frames a second on Artists; 64.7 and 65.2 with an MP3
  decoding; the Queue's 69.6 and 68.8). (On Albums the pictures' count
  moves by one or two from run to run with the covers that arrive: the
  build before this one gave 24, 16 and 23 in the touch's comparison and
  23, 13 and 23 here, this one 24, 15 and 22.) main was put back after it,
  the queue and the resume point as found; no one pressed anything on the
  device in either session.
  **A row's text goes straight into its sprite** and **the sprites lie in
  the PSRAM's fast half** (below: Text, and "The list's memory"): a row
  renders in 3.0-3.4 ms (5.6 before 0.14.0), and a fling draws in 1-2 ms a
  frame, 6-9 ms at most (23-31 ms with an MP3 playing). **What changes in place stays
  in place** (0.12.0, from the device's `ui` loop costs): a track change
  draws again only the rows on screen whose mark changes (the Library:
  usually none; the Queue: the one that played and the one that plays,
  the whole band only for a jump), a failed track's "!" its Queue row, an
  overlay's end pushes the rows as rendered without rendering them again
  (`ListView::redraw()` through `Ui::repaintList()`, unless a cover
  arrived under it), and the Output page's spinners push their patch
  alone (`ListView::pushOnRow()`, `ListScroller::pushRectAtScreen()`,
  through the scroll mapping: ~0.3 ms instead of a row rendered and
  pushed whole, ~11 ms, 8 times a second), and a tap on one of the Output
  page's screen and power rows draws that row alone (its group's four
  other rows on screen drew again with it: 49 ms a tap, MEASURED). **A
  press draws the control alone** (0.12.0): a sheet's row or its ✕ (the whole sheet rendered and
  the row pushed was 39 ms, twice a tap, MEASURED), the sleep sheet's pill
  (55 ms), the volume sheet's controls' row (36 ms), the jump grid's cell
  or its header's pill (58 ms), a dialog's button (44 ms); each is drawn
  again over the panel sprite as last rendered (rendered whole first when
  another overlay drew in it since) and pushed by itself
  (`gfx::pushRect()`). The hold mode's button goes the same way: its fill
  as it grows and its emptying, and a press cut short the hint's row too,
  so the panel always holds what the screen shows. And **the band keeps its scroll mode under Now
  Playing and the Dance tab** (`Ui::ensureScroller()`): their drawing goes
  through the same mapping as an overlay's (the dancer's box too,
  `DanceView::pushRect()`), so a switch from a list page neither clears
  the band first (168 rows: 21 ms of black before the page painted) nor
  shows it rotated, and the next list page draws it all again in place
  (`ListScroller::invalidate()`). The scroll mode ends, the band cleared
  first, only when a screen of its own takes the display
  (`Ui::endScroller()`). The band can
  be **shorter** (`Ui::setListBand()`: the Queue's selection mode, and
  since 2026-12-09 a playlist's edit mode, 72-197;
  the Library's status line, 72-219, set in `Ui::showTop()` before the
  page's first frame since 0.12.0: it came a pass later, a second full
  band draw and a flash at every Library open while the card worker had
  something to say, 34 + 45 ms MEASURED):
  the LCD's scroll area is defined again with a bottom fixed area
  (VSCRDEF's BFA), so a bar under the list (198-239) stays put while the
  list scrolls; the rail's pushes stop at the band's end. Under a modal,
  the jump grid or the coach cards, the band is left as it is, even when
  the status line ends, and changes once they go (`Ui::updateStatus()`;
  before, a line that ended under a sheet wiped it: MOOD-FILTERS.md
  9.4). An **empty list**
  shows its source's empty state (a disc and icon, a title, a line or two,
  up to two buttons, drawn in strips through the scroll mapping): the
  Queue's "Your queue is empty" (Open Library, Shuffle all), the Library's
  "No music found" and, with no card, "No microSD card" (Try again), or
  what is in when one is in that doesn't mount ("This card is exFAT",
  "... NTFS", "This card uses GPT", "Can't read this card": Storage). A
  row can have buttons of its own (the Output card's): the source gets
  where on the row it was tapped (`onTapAt()`) and where a finger presses
  (`Row::pressX`).
- **Text** (`ui/Fonts`, `TextFit`, `TextFold`, host-tested): DejaVu Sans 16
  and 13 and DejaVu Sans Bold 16 and 22 as anti-aliased VLW fonts in flash
  (546,165 B; `tools/vlw_font.py`), which cover ASCII, Latin-1, Latin
  Extended-A, Romanian's and Pinyin's letters, Greek, Cyrillic and the
  typographic punctuation (734 glyphs each). M5GFX makes a VLW font's line
  height its tallest glyph's ascent plus its deepest one's descent, so the
  generator fits the few glyphs that reach further (a capital with two
  marks, Ǘ; a breve on a capital, Ă) inside the font's own ascent and
  descent, taking rows from their marks and the gaps around them, never
  from the letter: the rows stay 19, 17, 19 and 27 px high, as with Latin
  alone (a host test checks M5GFX's rule on the arrays). M5GFX keeps 9 B a
  glyph of tables in PSRAM (26 KB for the four; loaded first thing in
  `setup()`, so they lie in its fast lower half: "The list's memory",
  below).
  - **A line into a sprite is written by the firmware** (0.14.0,
    `Fonts::drawFast()`): M5GFX paints a VLW glyph with a `writeFillRect()`
    a run, one for each row of its cell's background and one for each
    anti-aliased pixel, through the sprite's panel: some 94 us a glyph,
    2.9 of a list row's 5.6 ms (MEASURED). A line of the font's own glyphs
    with a background, into a 16-bit sprite, is instead blended straight
    into the sprite's memory from the glyph's rows in flash, step for step
    as `drawString()` and `VLWfont::drawChar()` paint it (the width, each
    cell's fill, each pixel's blend, the clip rectangle), an ASCII glyph
    found by its place in the font instead of a search of the glyph table:
    541 us a line against 1,312. Anything else is M5GFX's as before: a
    line with a glyph from the store (`drawMixed()`), one with no
    background, the LCD itself, another colour depth. Console `uiBv` draws
    the library's names both ways and compares the sprites' memory (7,047
    lines on the 19,533-track card, 0 different); `uiBf0` turns the path
    off.
  - **The list's memory** (`ui/HotMem`): PSRAM from 0x3FA00000 up shares
    core 1's cache with the code that runs there (RESAMPLER.md 10d), and a
    list row is a 27 KB sprite the loop fills and draws on core 1. The
    sprites used to be allocated when the UI starts, after the library: on
    a big card (an index of 1.79 MB) they landed above the line (MEASURED:
    0x3FAEC2B4 and up). So `setup()` reserves one block first, while the
    lower 2 MB are free (212 KB: `[ui] list memory: 212032 B reserved at
    0x3f802320, PSRAM, its lower 2 MB`), and the six row sprites, the rail
    and the shared strip take their pixels from it: a row renders in 3.4 ms
    there against 4.0 above the line (1.8 against 3.1 once its lines are
    cached). The decoders' pinned block is allocated after it and stays in
    the lower half (0x3F866120 on this unit).
  - **CJK and Hangul** come from a glyph store behind the fonts
    (`GlyphStore`, `CjkGlyphs16`: [I18N.md](I18N.md) phase 2): 10,557
    glyphs at 16 px, 4 bits a pixel, 1.05 MB of flash, read where they lie
    (no load, no PSRAM; `tools/glyph_store.py` from Noto Sans CJK's
    Japanese face, SIL OFL 1.1, `LICENSES/OFL-1.1.txt`). `Fonts::fit()`'s
    width and glyph test take the VLW font's glyph first, then the
    store's; `Fonts::width()` measures a stored text as it will be drawn,
    composed and folded first (`textfit::drawnWidth()`: a halfwidth or
    NFD name as its glyphs). Every role draws them at 16 px on the role's
    baseline (Small's a pixel lower, so the 16 px em box fits its 17 px
    row), moved down or cut so nothing leaves the row; Bold and Title draw
    them a synthetic bold (`glyphstore::embolden()`: each row's coverage
    spread a pixel right at half strength, the box a column wider and the
    advance a pixel longer), and measure them so. A line with a store
    glyph is drawn by `Fonts::drawMixed()` a glyph at a time: the VLW
    glyphs by M5GFX's own `VLWfont::drawChar()` (what `drawString()`
    calls), the store's composed in a box of up to 17 x 18 on the stack
    (RGB565 as the sprite keeps it, M5GFX's `swap565_t`) and pushed, over
    the cell's background, or read back and blended when there is none;
    aligned from its own width, as M5GFX's `textWidth()` would count a
    store glyph as wide as the line is tall. Every other line is M5GFX's
    `drawString()`, as before.
  - A name is composed before it is drawn (`textfold::Composer`: NFD
    text, a name another system stored decomposed or a tag editor's, as NFC
    in Latin, Greek, Cyrillic and kana; Hangul jamo as syllables; halfwidth
    katakana as the fullwidth, ｶﾞ as ガ), for the screen only. A character
    with no glyph in the font or the store is then a C1 control's cp1252
    character when the font has that (a Latin-1 tag's U+0092 as ’), else
    folded by `TextFold` ("ỹ" to "y", "Ａ" to "A", a stray combining mark
    or a variation selector dropped, '?' for the scripts neither has:
    Armenian, Georgian, Hebrew, Arabic, a Hangul syllable outside KS X
    1001...); a name too wide is cut with "…" (never between a letter and
    its combining mark). `textfit::wrap()` breaks lines at spaces and
    between Chinese and Japanese characters (not before a closing mark or a
    small kana, not after an opening one). The fonts' other scripts, and
    the plan for them and for a translated UI: [I18N.md](I18N.md). efont is
    out of the build (the font probe keeps it behind `UI_SPIKE_EFONT`).
    Licence: `LICENSES/DejaVu-Fonts.txt`.
  - **The order** the library's lists sort by and its rail's letters
    (`textfold::compare`, `compareSorted`, `railKey`, `secondKey`):
    composed, case and accents folded, symbols before digits before
    letters; the C1 controls as cp1252, fullwidth ASCII as ASCII, Latin
    Extended-B and Extended Additional by base letter (tables generated
    from Python's unicodedata by `tools/gen_text_tables.py`); a letter of
    another script by its script, then its Unicode lowercase, after the
    digits and before A-Z, so under the rail's `#`: the kana as one script
    (katakana as hiragana, a small kana as its large one), Hangul by code
    point with a lone consonant just before the syllables it begins, Han
    by code point. `library.idx` rules 4 (the first boot of that firmware
    rebuilds it once: from the records, or by a walk on a card that has
    none). Rules 5 (phase 3) marks a compilation's "Various Artists"
    line, drawn in the UI's language (`LibraryIndex::kVarious`).
  - **The width tests** measure each fixed text with the fonts' own data
    and the store's (test_ui_library's `fits()`), check that the font or
    the store has every glyph in it, and count a missing one as the space
    width, as `ui/Fonts` does.
- **Icons**: 1-bit bitmaps in flash (`tools/ui_icons.py` -> `IconData.cpp`).
- **Now Playing** (spec §6.1, mockups 01-04; its two menus, shuffle and
  repeat: [QUEUE-MODES.md](QUEUE-MODES.md)): the album's cover (96 x 96,
  its thumbnail, a note until it's made), the title (Bold 22 on up to two
  lines, else Bold 16 on up to three; a title with a glyph from the glyph
  store in it (Chinese, Japanese, Korean, or a symbol only the store has,
  such as ☆ ♪ →) always Bold 16, those glyphs bold: `TitleLayout`; its
  lines drawn with no background over the filled strip, as a line's row
  reaches into the next one's), the artist and the album as two plain
  rows under it, the progress and times
  (between them "4 of 16 · SPYDRONE": where it plays, mockup 01's
  output line, when it fits; the
  headphones not connected, "SPYDRONE (not connected)" alone when both
  don't fit, in 200 px: "WH-1000XM4 (not connected)" whole, 4 px clear of
  a 16-hour mix's times), the transport row ("DJ", Auto DJ's switch, where
  the volume button was until the volume design's E1; prev, play/pause,
  next, "..."), which has the room the old 40 px artist and album bands
  gave up, and under it the volume keys (a − over the A dot, a + over C,
  the level between). **Two menus, one job each** (the user's split): a tap anywhere on
  the cover, the title, the artist or the album opens the **navigation
  menu** (Go to artist, Go to album, Go to folder); "..." opens the
  **playback menu** (Shuffle, Repeat, Sleep timer). Neither row of text is
  a control of its own any more, so neither has a "›".
  - **The layout** (screen y; x 0-319 unless said; the constants and their
    static_asserts are NowPlayingPage.cpp's, the picture Pages.h's):

        36-37     background
        39-136    the cover's 1 px frame; the cover 96 x 96 at (12, 40)
        38-89     the title, x 120-310 (190 px): Bold 22, one line
                  centred at y 64 or two at 51 and 77; else (too long
                  for two, or with a glyph from the store: CJK, ☆ ♪ →)
                  Bold 16, centred: three at 47, 64 and 81, two at 55
                  and 72, one at 64
        90-112    the artist (Body, soft), centred at y 101, x 120-310
        113-135   the album (Body, dim), centred at y 124, x 120-310
        136       background
        137-157   the seek bar's strip: the track's waveform (99 bars of 2
                  px, x 12-307, mirrored about y 147; the playhead the
                  strip's height), or the plain line y 145-148 (the knob's
                  centre y 147)
        158-173   the text row: the times and the middle (Small) centred at
                  y 165 (a line with a glyph from the store at y 166)
        174-175   background
        168-239   the transport's touch: five zones of 64 x 72
        176-231   the transport as drawn: one 320 x 56 strip
                  (gfx::kStripH; 232-239 is background), the zones' centres
                  at x 32, 96, 160, 224, 288 and y 204

    The rows are 23 px (a Body line and 4): the artist's starts where the
    title strip ends and the album's ends on the cover's last row. Their
    text has the title's 190 px (the "›" and its 16 px are gone):
    "Unknown artist" (a track no tag or folder names; "(no artist
    folder)" before the tags, METADATA.md 3.7), "(loose tracks)" and
    "Built-in test track" fit, a longer name is cut with "…". The artist
    row is the track's artist (its tag's, else its album's line, else its
    folder's), the album row its album and, when the whole fits, its year
    ("Album · 2001"); both are drawn again when the catalog's names change
    under the playing track (`namesVersion()`). The transport grew from 48
    to 72 px when the bar moved up 24 px, and gave its last 22 rows to the
    volume keys with the volume design's E1 (2026-11-29): it takes touches
    on y 168-217 and is drawn as 44 rows from y 174. In it: **"DJ"**
    (Title), Auto DJ's switch, where the volume's icon and its "60%" were
    (a tap turns Auto DJ on or off, as its page's switch does; on,
    the active tab's plate, 52 x 42, behind letters in the accent; waiting
    or paused, the plate and amber letters; off, soft letters, no plate);
    prev and next at y 196; play a disc of r 21 at (160, 196), y 175-217;
    "..." its dots at y 188, and under them, at y 204, the shuffle and
    repeat indicator; a pressed zone a circle of r 21 (BTN_HI; the play
    disc turns soft). The icons keep their sizes: the room went to space,
    not to bigger glyphs.
  - **The volume keys** (y 218-239): A and C, the buttons right under
    them, step the volume on every screen (`ButtonPolicy`), and a touch
    that lands on these rows over A or C presses that button too (Input,
    "A key drawn over a button presses it": the page itself takes no touch
    here). B, under the level, does nothing at a click while this page is
    up (Input, "B's click is off on Now Playing"): the play button is the
    transport's. Over each dot (x 53 and 266) a disc of r 15 centred
    on the screen's bottom edge, so only its top half shows, ringed 2 px in
    the accent, with − or + in it; between them the level, x 76-243 at y
    230-233. A key is lit while a finger is on its button
    (`Input::stripPressed()`, read each pass: the click itself comes at
    the lift), and from a press or a step (the buttons', the headphones',
    the Output tab's) the level is in the accent and its value shows on
    its end for 1.5 s ("60%", Small, on a BTN_HI pill kept clear of the
    keys). Meanwhile `Ui` shows no volume HUD over the tab bar
    (`Ui::volumeOnPage()`). The glance leaves the row blank: there A and C
    only wake the screen.
  - **Where it takes touches** (`zoneAt()`, tested in this order):

    | y | x | Playing, paused, stopped | While a play waits |
    |---|---|---|---|
    | 218-239 | all | nothing from the page (the volume keys: over A and C a touch that lands here is that button's press, and never comes to the page; over B nothing takes it) | the same |
    | 168-217 | 64 px zones (a clamped right-edge reading is "...") | the transport | the transport |
    | 138-167 | all | the seek bar (inert when it can't seek) | the same |
    | 90-137 | 112-319 | the navigation menu | Play on speaker; Cancel from x 253, or a clamped right-edge reading |
    | 36-89 | 112-319 | the navigation menu | nothing (the title and the wait's status) |
    | 36-137 | 0-111 | the navigation menu | the navigation menu (the cover) |

    The navigation area is everything above the seek bar, its margins
    too: no dead pixels, and (no play waiting) no x test for the panel's
    skew to fool.
    While a play waits only the cover opens it, so a near miss above Play
    on speaker never raises a sheet over the very buttons. A toast takes
    y 36-71 first (to 77 for the sleep and idle toasts' buttons), as on
    every page: a tap there dismisses it.
  - **A Down on the navigation area lights it** (the house rule: a Down
    highlights): ROW_SEL on x 0-319, y 36-136 around the cover's frame,
    the title strip and both rows drawn on it, the cover as it is. A tap,
    a drag, a release or a cancel puts it back. Not while a play waits
    (the cover alone isn't lit). A drag that starts there does nothing; a
    long press has no hold there, so `Ui` ends it as a slow tap (lifted
    within 24 px): the menu, with the tap tick, never the double tick.
  - **The navigation menu** (a 4-row sheet from y 40 since the
    playlists' step 2b, 2026-12-09; a 3-row sheet from y 80 before),
    titled with the track's title (Small, dim): **Add to playlist…**
    first (no detail; since 2b), the track the menu was opened for to
    the playlist picker (the Library section's: `addToPlaylist()`, a
    `noinline` frame of its own for the title's 96 B, then
    `Ui::pickPlaylist()`, "<title>, 1 track" under the picker's title;
    the picker pushed over Now Playing once the answer is done, Back
    from it Now Playing; `[ui] now playing: add to a playlist:
    "Lanterns Over the Water" (track 1234)`), then, where a 3-row sheet
    had them (y 116-235, so their taps are as they
    were), **Go to artist** (its detail the artist
    it opens, the folder's, by its shown name, or "(no artist folder)"),
    **Go to album** (the album it opens, or "(loose tracks)"), **Go to
    folder** (the track's folder, cut from the left by
    whole folders, as the Folders header cuts its path: "…/Daft
    Punk/Discovery"; "/music" for a track at the root). Each detail is
    Small, dim, right-aligned in what its label leaves (183, 174 and 177
    px). Go to artist opens the Library at the artist, Go to album at the
    album (one Back from its artist), each **scrolled to the playing item
    and tinted**; Go to folder opens the chain of folders from /music down
    to the track's, one Back apart, on the Folders view, the playing
    file tinted (what "Show in folders" did). The Library's page is
    drawn over the sheet, Now Playing not again under it first
    (`Ui::sheetLeaves()`, as the playback menu's Auto DJ row below: a
    row's tap took 92 ms with that draw, 49 without). The sheet acts on
    the track it was opened for: a track change under it still goes where
    its details said. Add to playlist… leaves the page the same way, and
    asks the menu's checks again at its answer (the index may have gone
    while the sheet was up), then the picker's own (the fence, "Updating
    the library: a moment"; no store, the amber "Couldn't save it to the
    card"). With it the menu is full (4 rows, SheetLayout's `kMaxRows`):
    LISTENING-STATS.md 7.8's planned "Go to Most played" row (S4) needs
    another home, the owner's call 15 of 2b's plan. A scripted close is
    its ✕, `uit290,58`: `uit160,60` lands on the 4-row sheet's title row
    and closes nothing. When nothing in it could act there is no sheet, only a
    toast, with the tap's tick: a built-in track, "A built-in track isn't
    in the Library"; the index not ready (a rebuild), "The Library isn't
    ready yet" (the built-in text said that, wrongly, until now); a
    synthetic browse (`uil<n>`), its refusal as before.
  - **The playback menu** ("...": a 4-row sheet from y 40, titled
    "Playback"): **Shuffle** ("On", "Off"), **Repeat** ("Off", "All",
    "One"), **Sleep timer** ("Off", "23 min", "End of track": it
    follows the timer while the sheet is up) and **Auto DJ** ("On",
    "Off", "Waiting", "Paused": `autodjview::rowState()`, below). Each
    state is its row's dim detail on the right, as the Sleep timer row's
    always was. **A tap on Shuffle or Repeat changes it in place**: the
    tick, the row's new state, its highlight gone, and the sheet stays up
    (Repeat goes Off, All, One, Off; a change from the console shows on
    it too). Sleep timer closes it and opens the Sleep timer sheet, as
    before; Auto DJ closes it and opens Auto DJ's page over Now Playing
    (below; until 0.16.0 a tap switched Auto DJ in place, as Shuffle, and
    its page was the Output tab's). The page is drawn over the sheet:
    Now Playing isn't drawn again under it first (`Ui::sheetLeaves()`, a
    row whose tap leaves the page; drawn whole and covered at once by the
    page's first frame, Now Playing flashed between the two, the owner's
    report of 2026-12-07: the tap's event took 90 ms with that draw, 47
    without). Until Auto DJ's row came (2026-10-14) it was a
    3-row sheet from y 80 with Sleep timer last, so that a quick second
    tap on "..." (y 168-239), landing on the sheet's lower rows (156-235),
    would open a sheet rather than change anything. Now the rows are
    Shuffle 76-115, Repeat 116-155, Sleep timer 156-195 and Auto DJ
    196-235: a second tap there would land on Sleep timer or Auto DJ, and
    the 300 ms guard is what keeps it off them. **Every sheet ignores a
    touch that starts within 300 ms of its opening** (as the volume sheet
    does): what keeps a double tap on "..." off Sleep timer and Auto DJ,
    and a double tap on the album row off Go to artist.
  - **Shuffle and repeat** (the player's: [QUEUE-MODES.md](QUEUE-MODES.md)):
    shuffle is a toggle that reorders the queue itself. On, what is up
    next is shuffled and what plays plays on; off, the queue's own order
    comes back, the playing entry in its place. The Queue tab shows the
    order that plays. Repeat **All** goes from the last entry back to the
    first, gaplessly; **One** plays the entry again at its natural end (a
    gapless join to itself), and next and prev still move; **Off** (the
    default) stops after the last entry. Both outlive a restart: shuffle
    with the queue (`queue.txt` version 2), repeat in NVS
    (`queue`/`repeat`). The sleep timer wins over Repeat One: End of
    track, album or queue pauses at this track's end, the same entry cued
    at 0:00. "Shuffle all" (the empty states, on a card with no usable
    Auto DJ index) turns shuffle on and plays the library from a random
    track, as one edit: its toast's Undo puts back the queue and the
    shuffle mode it found. With Auto DJ: [QUEUE-MODES.md](QUEUE-MODES.md)
    section 16.
  - **The indicator**: in the "..." zone under its dots (centred at
    (288, 204), in the Now Playing accent): a small shuffle glyph while
    shuffle is on, a
    small repeat glyph for All (the loop, 14 x 11), the same loop with a
    bold "1" beside it for One (20 x 11: a 2 px stem, 9 rows; a "1"
    squeezed inside the loop didn't read on the device), the two side by
    side, 4 px apart, when both are on (38 x 11 at most, x 269-306, y
    199-209); nothing when neither is. It sits
    on the control that changes it. It is drawn with the transport, which
    is drawn again when either changes; the page under a sheet is frozen,
    so a change made in the menu shows as the sheet closes.
  - **While a play waits for the headphones** (`PlayGate`): the play
    button is a spinner (a tap cancels the wait), "Waiting, 24 of 86" is
    the progress line, the title strip has the title on one line (Bold 16,
    y 47) over "Waiting for SPYDRONE…" (Small, amber, y 64) and "try 2 of
    3" ("looking for them", "connecting": Small, dim, y 81), and the
    artist and album rows give way to two plain buttons, **Play on
    speaker** (x 116-251) and **Cancel** (x 256-317), drawn at y 94-129
    and taking y 90-137 (out loud is a choice, not the way on: neither is
    the accent).
  - **While a sleep timer runs**, the progress line has a moon and "23
    min" ("track", "45 s", "fading") after "4 of 16 · Speaker"; when both
    don't fit the output's name goes first ("4 of 16" and the moon), then
    the line (the moon alone), but the amber "SPYDRONE (not connected)"
    never does (the moon, or nothing of the timer, beside it:
    `uitext::sleepLineFit()`; see "Sleep timer" above). The indicator
    isn't on that line, so nothing there gives way to it.
  - **Haptics** (all `Ui::tick()`: 33 ms at 235, ruled by the haptics
    setting; no hold anywhere here, so never the double tick): one tick
    per tap that acts. The navigation tap (with its sheet or its toast),
    each row of either menu (Shuffle and Repeat on every tap), ✕ and a tap
    outside a sheet. Nothing on a Down, on a drag, or for a touch the
    300 ms guard swallows. The transport, the waiting buttons and the seek
    bar keep theirs (SEEK-BAR.md section 4.3).
  - Only what changed is redrawn: the cover when the album changes or its
    thumbnail arrives,
    the text when the track does (the title strip also when the wait's
    status does), the text row once a second (320 x 16), and with it the part
    of the bar's strip a moved playhead needs (all of it, 320 x 21, on a look, a
    shape, a track or a play state, in one push with the text row when that is
    due too: SEEK-BAR.md 4.5), the transport on a change (the play state,
    Auto DJ's state, shuffle, repeat; a press on it draws its zone alone, 64
    x 44: the whole strip, twice a tap, was 12 ms each, MEASURED when it was
    56 rows), the volume keys on a change (the volume, a finger on A or C,
    the value's end), and the bar on the 30 fps frame deadlines while a
    finger scrubs it.

  **The progress line is a seek bar.** Its design is
  [SEEK-BAR.md](SEEK-BAR.md); the mapping and the touch are
  `lib/core/SeekBar` (host-tested in test_seek_bar), the player's side
  `PlaybackController::seek()`.
  - **Where it takes touches:** the full width, from y 138 down to the
    transport (y 167), whether or not a play waits.
    - That is the bar's strip from its second row, and the text row down
      to where the transport's touch starts (the text row's last 6 rows
      are the transport's: drawing only). The line's centre is y 147, so a
      tap aimed at it lands on both sides of it.
    - Above them is the navigation menu's area; while a play waits, Play
      on speaker and Cancel, whose touch ends at y 137.
  - **A tap** goes to the second under the finger.
  - **A sideways drag** scrubs, with a tick as it starts.
    - From within 16 px of the knob, the knob moves with the finger
      without a jump. From anywhere else, it comes to the finger.
    - The music plays on meanwhile, and the drag seeks **once, at the
      lift**.
  - **Where it can go:** whole seconds, from 0:00 to the length less 6 s
    (the tail rule's 5 s and a second). The panel's clamped readings at
    either edge reach both ends.
  - **While a finger scrubs:**
    - the line thickens, or the waveform dims with a knob on it;
    - a marker shows where it plays;
    - a large readout ("2:31 +1:21") takes the row above the bar's strip
      (y 110-136, the full width: over the album row, the artist row's last
      3 rows, the cover's lowest 26 rows and its frame's last, which come
      back at the lift), on the side away from the finger, and the text row
      is blank.
  - **Nothing is seeked when:**
    - the knob ends within 4 px of the marker, or on the second already
      playing. It snaps there with a tick, and the readout says "no
      change". A tap there does nothing too;
    - the finger slid off the bar, above y 103 (onto the artist row or
      higher) or onto the strip. The readout says "Release to cancel",
      with a tick;
    - the track changed under the finger.
  - **What a seek does** (`PlaybackController::seek()`, SEEK.md 6.7):
    - playing, it starts there at once;
    - paused or waiting, it stays so, and the next play and the next
      boot's resume point start there.
    - Until the backend has taken a start up, Now Playing (and the tab
      bar) show where it was asked to start, with the length the player
      was told. So the old second never comes back, and no dotted line
      flashes.
  - **The knob:** a resting knob (r 3) shows that the line can be moved.
    There is none, and the line takes no touch, when:
    - the length isn't known (the dotted line);
    - the track failed;
    - the track is under 10 s;
    - the backend can't start it part of the way in
      (`IAudioBackend::seekable(path)`, asked of the current entry's path
      by `PlaybackController::seekable()`, however it became current: no
      format today; an Opus track was refused until its seeks were built,
      [OPUS.md](OPUS.md) M3).
  - **The waveform** (SEEK-BAR.md 4.1; `lib/core/WaveBar`, host-tested in
    test_wave_bar): when the card's waveform index has a shape for the
    track, and its length agrees with the player's, the line's place is 99
    bars of 2 px, mirrored about the same centre row, played in the accent
    (DIM unless playing) and the rest in BTN_HI, with a playhead of 2 px
    and no knob at rest; under a finger a knob on it. A track or a card with
    none has the plain line, in the same place, and nothing else moves. An
    inert bar never has bars. The bars appear when they arrive, with no
    animation, and a repaint draws them from `app/Waves`' record.
- **The glance** (Output > Touch when off: Track, [ENERGY.md](ENERGY.md)
  item 2; `Ui::setGlance()`): Now Playing, read-only, over the dark UI for
  10 s after a touch on the off screen. It is `NowPlayingPage` in Glance
  mode, a second instance the `Ui` owns beside the real page: never
  `page_`, never given an event. Each branch that differs tests a const
  `readOnly_` that is false for the real page, which draws and acts as it
  did (Pages.h: anything that can be pressed checks `readOnly_`). What
  the glance draws differently:
  - the transport's strip (y 176-231) is one Small line centred on (160,
    204) in 296 px (`uitext::kGlanceHintW`): "Power button for controls"
    (`glance.hint`) in DIM, or in the idle power-off's last 30 s its
    countdown in amber (`IdlePolicy::warnText()`, the toast's text, which
    has a second room for it); no zones, no play disc, no spinner. It is
    drawn whole, and again only when the countdown changes;
  - the plain line has no rest knob (there is nothing to grab; the bars
    have none at rest anyway);
  - a play waiting for the headphones shows the artist and album rows,
    not its buttons;
  - nothing playing, or no card: the empty state in y 36-175 without its
    buttons, the hint's line under it, then the background to y 239.

  The top row, y 0-35, must not look like a tab bar: on the background
  (no surface, no divider), only the Output cell's content at the tab
  bar's pixels (the output's icon in its colour, the volume, the battery
  with its low blink and charging colour), drawn by
  `TabBar::updateGlance()` with the cell's own code, redrawn only when
  one of those changes (never for the EQ bars), and leaving the real tab
  bar invalid, so its next update draws it whole. `setGlance(true)`
  (`ScreenControl::apply()`, after the sleep-out and before the
  backlight) refuses, and says so, unless the UI is up, not suspended and
  dark, and returns whether it drew (`[ui] glance: drawn in N ms`);
  `setGlance(false)` draws nothing (the sleep-in, or the whole screen's
  redraw, follows). Every glance draw goes through `drawGlance()`, which
  lifts the dark gate and the toast's cover for its own draws only and
  puts both back, as `Ui::identify()`'s banner does ("Host status"); it
  draws through the list band's mapping. `Ui::loop`'s dark branch takes
  in covers and waveforms and redraws what changed (Now Playing's own
  diff: a new title, the cover, the waveform, the time once a second; no
  frames), counted as the page's time (a slow pass names "the glance"). A
  change of the hardware scroll's state, and `libraryChanged()` /
  `libraryUpdating()` (whose `showTop()` can paint the Library's band and
  reset the scroll registers in the dark, past the gate), draw it whole
  again. `Ui::onEvent` returns at once while glancing: only the console's
  scripted finger gets there (the latch swallows every real touch), and
  its own wake opens the whole screen. `coversAllowed()` is true on the
  glance, so its cover and waveform load (`CardTasks` runs its lit slices
  for those 10 s). The PWR key gives `setDark(false)`'s `redrawAll()`,
  the UI where it was: after a glance a list page's band and the Library's
  status line are painted whole at once, under a modal too, so no glance
  pixels show. `suspend()` ends it; `resume()` in the dark draws it whole
  again if the policy still wants it. Its second cover sprite (98 x 98,
  RGB565: 19,208 B of PSRAM) is made at its first `enter()` and kept
  (never, if the choice is never Track). `ui` says `up, GLANCE (...)` and
  what the glance shows.
- **The Library** (spec §6.2, mockups 07-15, with the grafts): the root's
  header is the search's magnifier (the Library's search, below) and the
  **view pill** (the playlists design's B, picked 2026-12-07, in place of
  the segmented control **Artists | Albums | Folders** it had until then:
  a fourth view couldn't fit a segment): the view's icon, its name, the
  list's row count (Small, drawn whole or not at all) and a caret,
  `lib/core/SearchLayout`'s numbers. A tap opens the **view tiles**
  (`src/ui/LibraryTiles`, an overlay as the jump grid is, over the list's
  band; `lib/core/ViewTiles`' geometry and hits, host-tested on the
  calibrated and the lab's uncorrected panel): Artists | Albums,
  Playlists | Folders, Stats | Tracks' place (a title sort, not built;
  Playlists was a place too until the playlists' step 2a, 2026-12-08,
  below), 149 x 50 px each, the view shown
  ringed in the accent. A tile switches the view (the root PageRef's id;
  each keeps its own scroll; the view shown again goes to its top) and is
  saved (`ui`/`lib_view`, schema 8: the next boot opens on it); a tap on
  the header closes them, a touch within 300 ms of the opening goes
  nowhere. The tiles' object is 3 B, in the Ui's padding (no growth); a
  tile's face (label, icon, count, live) is built for each draw
  (`LibraryPage::tileFaces()`). Artists A-Z (a disc with the initial, "1 album, 14
  tracks") > an artist (its Play / Play next / + Queue bar, "All tracks",
  its albums with covers, newest first: "2001 · 14 tracks") > an album's
  or all its tracks (a track's own artist under it where it isn't the
  album's line; an album of several discs has a "Disc 2" row before each
  disc's first track, `librarytext::Discs`; the header "Artist · 2001 · 14
  tracks"). **Albums**: every album A-Z with its 40 x 40 cover, its artist
  line and year. The texts are `lib/core/LibraryText`'s (docs/METADATA.md
  3.7). **Folders**: a folder's
  folders (amber icon, "1 folder, 13 files, 1 other"), then its audio files
  (a file icon, the name, an MP3/FLAC/OPUS badge); the header's second line is
  its counts, whole ("14 audio files, 1 other"), and, when 60 px or more
  are left beside them, the folder's place cut from the left
  ("…/Kavinsky"; beside "‹ Library" there is no room, and "/Daft…" said
  nothing on the device); the root's bar is **"Play all N"** and
  + Queue instead of a Play that would quietly replace the queue with the
  whole card. Every container's list starts with its bar; a tapped track
  or file opens the **inline action row** under it (Play: its album or
  folder from it, the rest following; Play next and + Queue: it alone);
  **a long press on any row** gives the same three in a sheet; on a track
  or file the card's Auto DJ index knows (a usable index, and
  `UiHost::autoDjHasNeighbours()`: a row in the joined maps, or, before
  the join, the track's path hash in the index's path map, a binary
  search of a few small reads), a 4-row sheet whose **first** row is
  **Auto DJ from here** (below), so Play, Play next and + Queue stay
  where a 3-row sheet has them and a tap from habit never lands on
  another action. Since the playlists' step 2b (2026-12-09) the sheet's
  last row is **split** (Overlays above): **+ Queue** on the left half,
  as before, and **+ Playlist…** on the right, which hands the row's
  tracks (their first 5,000) and its name to the playlist picker
  (`LibraryTabPage::act()`'s action 3, `libraryparts::kToPlaylist`,
  through `Ui::pickPlaylist()`; below) and leaves the page
  (`Ui::sheetLeaves()`: the picker is pushed over the sheet once its
  answer is done, the page not drawn again first; a refusal stays, the
  page drawn under its toast). The same row on every hold sheet of the
  Library tab (its lists, the search's results, a playlist's tracks, a
  Playlists row, the listening stats' shelves, which share
  `LibraryTabPage::onHold()`), on both sheet sizes: the 4-row sheet's
  shift makes either half's answer the same action. + Queue's label
  moved from x 16-87 to the left half's centre (x 80), still under the
  finger that knew it; a tap on the right part of the old full-width
  row now opens the picker, whose ✕ closes it with nothing changed
  (the owner's call 33). Deeper than
  one level the header's pill is **"‹ Library"**, the root crumb (its
  label in Bold up to 82 px, else Small: the title keeps its room; hit
  from x 240 to the edge, or, when it starts left of English's, from its
  round end and chevron in: `uitext::headerPillZoneX()`); never on the
  search's pages (below): the keys draw their own header, and the
  results' ‹ goes back to the keys. The row
  holding what plays (its artist, album, track, the folders on its path) is
  tinted in every list. The rail and the jump grid are on the Artists and
  Albums lists, the Playlists view (since 2026-12-08) and on folders of
  folders, once over 30. **Mood filters**
  (docs/MOOD-FILTERS.md 4.2, 7.2; frames `in-rest`, `inA-*`, `A-*`): on
  the card's library with mood words (`LibraryIndex::hasMoods()`; not
  behind the fence, not `uil<n>`'s), the Albums list's first row is the
  filters' (`ListView::HeadRows::topBarIsRow()`: an item in the top bar's
  place that scrolls with the list, so the A-Z rows stay sorted). At rest
  a funnel, "Filters" and "1,741 albums"; a tap opens the editor
  (Overlays, above). With a filter on: the funnel in the accent on its
  plate, what is set ("Relaxed · Instrumental": Body, else Small, then
  cut) over "312 of 1,741 albums", and a cross on a disc (at 232, 284 or
  292 as the list is 284, 312 or 320 wide) that clears it, no Undo. The
  list then holds the albums where most analysed tracks fit (`2*pass >
  analysed`, `lib/core/FilteredAlbums`: a u32 an album, in PSRAM, carved
  when a filter goes on); `rowAt`, `rows` and `railRows` read it, so the
  rail (only over 30), the jump grid, the covers and the tint follow, and
  none fitting leaves "No albums match these filters" under the row.
  Scrolled 42 px or more, a dot after the pill's "Albums" says a filter is
  on (redrawn only while the list rests; the Albums tile picked again goes
  to the top). A closed editor with a change reloads the list at its top, once.
  The filter is the page's, in RAM: kept through the other pages and
  tabs, forgotten by a boot (D6). The fence and a rebuild drop the albums
  and keep the filter (`Ui::libraryUpdating()`, `libraryChanged()`):
  worked out again when Albums next shows (the same pass as `gm<hex>`'s
  albums, 14-31 ms idle at 1,707 albums: MOOD-FILTERS.md 9.6). A card
  with no mood data drops it; no memory for the albums keeps the old
  filter, with `toast.no_memory`. **Listening stats** (docs/LISTENING-STATS.md
  7; S3b, host-tested, not yet on a device): the view tiles' **Stats** is
  the way in (until the view pill, 2026-12-08, the Artists list's first
  row, with the lifetime line: its helpers, `statsview::entryDue()` and
  `entryLine()`, are still in lib/core with their tests), live while the
  hub can show (`statsview::hubReachable()`: the stats on, not behind the
  fence, not `uil<n>`'s; with the card out the hub says so), else FAINT,
  its tap the double buzz. It opens the **hub**: the lifetime in its header, then
  six rows (Last 7 days, Most played, New finds, Old favourites, Not
  played yet, Recently played), each open with its line from the visit's
  snapshot (or the phase's, "Counting plays…"), or disabled with its
  reason ("Opens 6 Dec, after a month of plays" in the first month,
  "Needs dates" with no clock; its tap the double buzz and a toast), and
  with no clock row 1 is the status row ("No dates yet: the clock isn't
  set"). A Try again row follows them when the ask came to nothing, or
  when the card is back ("The card is back": the owner's call,
  2026-11-22); with nothing played the hub is the empty state with
  Shuffle all, and with the card out its No card line alone. The rows
  open the **shelves**: Most played, with its tray of windows (7 days,
  30 days, All time, as the days counted allow) as a lead item; New
  finds; Old favourites; Recently played, under its days' headings, or
  with no clock this session's plays first and then Earlier's (the
  owner's "Yes, fix the order", 2026-11-24): each a ranked list of tracks
  with a top bar, a row's tap its bar, a hold its sheet, acting through
  the queue's id view over the snapshot; Not played yet, its albums A-Z
  with their covers, the rail and the jump grid. And **Last 7 days**: no
  items, its picture (the week's time and plays, seven bars, the big day
  and Auto DJ's rate) drawn whole in three strips through the list's
  body hook (`drawBody()`). A stats page holds its counting days from one
  `enter()` to the next, so a new UTC day (or the clock set back) never
  moves the hub's rows 3-5 or the tray under the finger: they follow at
  the next `enter()` or the wake, or at the lifetime's first whole
  reading (the boot fold's end, a re-read's end, the clock set).
  The lists are the visit's snapshot, asked as the pages come up and
  released as they go (Library and queue's Listening stats bullet).
  **The Playlists view** (the playlists design's step 2a, 2026-12-08: its
  canvas's Playlists and PlEmpty frames, the rows' glyph look rather than
  its mosaic; the files, the store and their refusals in Library and
  queue's "Playlists"; built and host-tested, not yet on a device): its
  tile is live with the count (the held list's, else the tile's one pass
  over the folder's names), its glyph `icons::kPlaylist` (22 x 18), SOFT.
  The list: the **New playlist** row first (the top bar as a row, as the
  Albums list's Filters row: [+] on a 40 px plate in the violet, "New
  playlist" over "Name it, then add from any list", a chevron; only on
  the card's library with a store), its tap the name pad (below); then,
  with one playlist or more, the heading **On this player** (Bold in the
  accent from x 12, its count Small DIM at the right, a DIV rule under
  it: `uitext::kSection*`; no tap, no hold), then this player's playlists
  A-Z (`textfold::compare`, the folders' order): the glyph on its plate,
  the name over "24 tracks · 92 min" (`playlist::subText()`: the Queue's
  time, minutes to 99, then "1 h 32 min", rounded up, "+" while a length
  isn't known: `queueview::appendTime()`, which rounds up with no sum
  that wraps, so a header's 4,294,967,295 s, a computer's edit, reads
  "1193046 h 29 min", not "0 min"; the count alone where the whole line
  doesn't fit the 204 px beside the rail, as French and Polish at the caps), a chevron. With
  none: the New playlist row, then "No playlists yet". Past 30 rows the
  rail, the heading's key the first name's so the keys never go down; the
  jump grid's title "Playlists". A tap opens the playlist's page; a hold,
  the sheet "Road trip, 24 tracks" with Play, Play next and + Queue (no
  Auto DJ row; the file read for the act and given back:
  `LibraryPage::actPlaylist()`; an empty one says "Nothing in it yet", one
  whose lines are none of the library's tracks "Nothing here", as their
  pages say), and since step 2b + Playlist… on the last row's right
  half: the playlist's tracks the library lists (its hidden lines not
  carried, as its Play and + Queue: the owner's call 23) and its name to
  the picker, which lists this playlist too (picking it says "Already
  in"); the folder is read three times then, the view, the picker and
  the view again after it (call 13).
  Behind the fence the fence's line and no New playlist row; with no
  store, or on `uil<n>`'s library, "Nothing here"; with no list (the card
  held, failed or answering none: Library and queue's "Playlists",
  Refused) "Nothing here" under the New playlist row. The list is read at
  the view's `enter()` and at the switch to it, and given back at its
  `leave()` and the switch away. Since step 2c a playlist's delete (its
  edit mode, below) comes back to this view with "Deleted" over the name
  and Undo, its listing having purged the other deleted playlists' files
  (up to 4 a listing, the rest at the next: Library and queue's
  "Playlists", the listing); that Undo puts the playlist back in its row, the view listing
  again (step 2c's call 15: the page isn't reopened).
  **A playlist's page** (`PageKind::Playlist`, its id the playlist's;
  read only until step 2c): ‹, its name, "24 tracks · 92 min" (the
  library's tracks of it: a
  line the library doesn't list is hidden, and kept in the file) and,
  since step 2c, the **Edit pill** at the header's right (below); the top
  bar **Play**, **Shuffle**, **+ Queue** (Play from the first, or a random
  one while shuffled; Shuffle as `Ui::shuffleAll()`: the playlist
  shuffled, shuffle on, Undo on its toast; + Queue with View to the
  Queue; each with the containers' cap, refusals and toasts); its tracks
  numbered by their place (`ListView::number`'s 30 px cuts 1,000 and up,
  as the Queue's), each title over "Artist · Album", with the inline bar
  (Play plays the playlist from it) and the hold sheet every list has.
  Empty: its empty state (the glyph SOFT on a disc, "Nothing in it yet",
  "Hold an album, artist, folder or track, then tap + Playlist.", whose
  button is the hold sheets' right half since step 2b, and **Go to Albums**: the Albums view, not
  saved as the view, a jump as Now Playing's Go to). Not whole, gone or
  the card failed: "Can't read this playlist". No crumb (the Edit pill,
  since step 2c, is the header's one pill), no rail, no status line
  (`Ui::statusLineFor()`; the Playlists view keeps it). The playlist is
  read at the page's `enter()`, before anything reads `index()` (the doc
  carries its index's `buildStamp()`, so a rebuilt index shows none and
  `act()` refuses a stale doc), and given back at `leave()`: back, a push,
  a tab, the fence's `resetLibraryTab()`, a rebuild and `suspend()` all
  pass there. Plays from it are queue plays, their source the queue's as
  for any other: shuffle while the queue is shuffled (its Shuffle turns
  that on), else manual (METADATA.md 2.20.3: no playlist source).
  **A playlist's edit mode** (2026-12-09, the playlists design's step 2c
  and its canvas's PlEdit frame, with the owner's decisions D1-D4 of that
  day; `ui::PlaylistEditor`, its Ui side `src/ui/UiPlaylistEdit.cpp` and
  `UiPlaylistEditMore.cpp`, its bar `src/ui/EditBar.cpp`, its rules
  lib/core `PlaylistEdit`'s, host-tested in test_playlist_edit and, with
  the firmware's fonts in every language, test_ui_playlists; the edits
  themselves in Library and queue's "Playlists"; built and host-tested,
  not yet on a device). **The Edit pill**: the Queue's ("Edit",
  `queue.edit`, Small past 60 px as there: German's "Wählen", Italian's
  "Scegli" and Russian's "Выбор" say "select", which still names the
  mode; step 2c's call 5) at the header's right, on every playlist of
  this player read on the card's library, an empty one too, which can
  be renamed or deleted only through it (step 2c's decision D2); none
  behind the fence, on `uil<n>`'s library, with no store, or while the
  playlist isn't read (`LibraryPage::editPill()`). It takes 62-87 px
  from the name and the line under it (the line's room 282 px without
  it; beside it `uitext::headerRight()` of the pill less 28, 195-220 px,
  219 in English), so a long name is cut sooner and the time gives way sooner;
  "No tracks yet" fits beside it in every language (test_ui_playlists).
  Its tap (`Ui::beginPlaylistEdit()`): refused behind the fence
  ("Updating the library: a moment"), with no store (the amber
  "Couldn't save it to the card"), with its playlist not read (the
  double buzz), with no memory for the editor or its ticks
  (`toast.no_memory`); else the editor is made, the list loses its top
  bar with the same rows kept on screen (an inline bar folded first,
  then the offset one row's pitch less: step 2c's call 31), the band
  126 px (`QueuePage::kEditBand`, the Queue's mode's), the bar drawn
  under it and the header again: `[ui] playlists: edit mode on
  (0000002a, 24 rows)`. **What it shows**: the header ✕ at the left (no
  ‹), the name, and beside it when it fits whole there, else under it,
  "3 selected" (`queue.selected`, Small) or, with none ticked, "Tap
  tracks to pick them" (`playlist.edit_hint`: under the name it has 187
  px from x 36 to the pill in the narrowest language, which every
  language fits, so it is never cut), and the pill **All**, or **None**
  once every row is ticked (none with no rows); the canvas's header,
  not the Queue's "3 selected of 24" (step 2c's call 4). The rows, in the
  126 px band (three of them), are the page's with ListView's
  checkboxes (an empty ring, or the accent's disc with a check: the
  Queue's selection mode's); a tap ticks a row or unticks it, and so
  does a long press (`LibraryPage::holds()` is false in edit mode: no
  hold sheet, so the picker and + Playlist… are out of reach; Now
  Playing's Add to playlist… is another tab, which ends edit mode
  first). On an empty playlist the band says "Nothing in it yet" (its
  empty state's Go to Albums would sit under the bar). **The bar** (y
  198-239, `editbar::drawPlaylistBar()`): **Remove N** where the
  Queue's is (x 6, 140 px: red with rows ticked, else "Remove" outlined
  in FAINT; its label beside the trash in Bold within 104 px, else alone
  in Bold within 132 px, else in Small, so a 4-digit count shows whole
  in every language: `uitext::removeLabel()`, `editbar::drawRemove()`,
  the Queue's bar's too since this step, step 2c's call 25), then **▲**,
  **▼** and **…** as three 50 px icon buttons at x 152, 208 and 264, 6 px
  apart to x 314 (the canvas's 114 / 52 / 52 / 72 left "Remove 120" no
  room in English, nor two digits in German: step 2c's call 2); ▲ and ▼
  in TXT when a move that way changes something
  (`playlistedit::canMove()`), else FAINT and pressing nothing (a block
  already at the edge too: step 2c's call 26), … always live. Every
  event of a touch that goes down on the bar is the bar's
  (`LibraryPage::onEvent()` → `Ui::editBarEvent()`: a drag scrolls
  nothing; a swipe up from the strip still scrolls the list, the
  Queue's rules); only what would act presses
  (`uitext::plEditBarAt()`: each gap split at its middle, … to the
  edge), and its tap acts where it went down, its press drawn away
  first (a Remove or a move writes the card before the next draw).
  **Remove** (`Ui::editRemove()`): the ticked rows out of the file at
  the tap (`UiHost::playlistRemove()`), edit mode kept with nothing
  ticked over the rows left (the canvas; step 2c's decision D3: the
  Queue's Remove ends its mode), the list loaded again, "Removed 3
  tracks" with Undo, which puts them back where they were. **▲ / ▼**
  (`Ui::editMove()`): the ticked rows one place, their ticks following,
  written at the tap, no toast (step 2c's call 27); the list keeps the
  block the listener watches in view (`playlistedit::revealAfterMove()`:
  of the moved, ticked blocks on screen, the topmost's top for ▲, the
  bottom one's bottom for ▼; none on screen, that edge of the moved
  block nearest to it; a block left at the edge is never the one: step
  2c's call 36), and a playlist's Undo toast up goes (its record went
  with the write: step 2c's call 10). Every edit is written at its tap
  (step 2c's decision D1), so no way off the page has anything to save;
  near 5,000 lines a tap holds the loop about 0.85-1.0 s (ESTIMATED),
  and a second ▲ that lands and lifts inside it isn't seen. **The
  answers** (`Ui::editAnswered()`, its text in a frame with no card
  under it: when the file changed or a write may have, the caller has
  had the page read it again first): nothing ticked, nothing that moves,
  or a playlist the store doesn't hold, the double buzz; the fence, the
  card held or another index's doc, "Updating the library: a moment";
  no memory, its toast (nothing removed: a Remove has its Undo or isn't
  made); the file changed, gone or not whole: the page has read it again,
  and if it still reads, the double buzz and `[ui] playlists: edit: read
  again (the card was mounted again, or the file changed): tap again`
  (most often the same card mounted again; the next tap acts on the
  file as read now: step 2c's call 35), else "Can't read this playlist";
  no store, no card answering or a write that failed, the amber
  "Couldn't save it to the card". **…** opens the **More sheet**
  (`Ui::openEditMore()`, its owner the page, titled with the name):
  **Rename…** and **Delete playlist…** (red). Rename… is no leaving row:
  its pad opens over the page (Overlays above: the name pad's rename
  mode), which a leaving row would draw again whole. **Delete
  playlist…** asks first, in a dialog (`Ui::askDeletePlaylist()`, its
  owner the page): its title "Delete Road trip?", the name cut to what
  the words leave and never the words (`librarytext::nameIn()`, Bold
  within 260 px: a long name ends in "…" before the "?"; a draw's own
  cut would take Japanese's verb), its body "Its 24 tracks stay on the card; only the
  list goes." (the tracks the page shows, the library's; with none, "No
  tracks yet": step 2c's call 24), **Cancel** and a red **Delete**.
  Delete lies under the sheet's row, so the dialog takes the sheet's
  settle: a touch within 300 ms of its opening goes nowhere (`[ui]
  dialog: a touch right after it opened, ignored`; step 2c's call 38;
  the Queue's Clear queue and Output's Forget and Remove calibration,
  opened from a sheet row the same way, don't stamp it: an open
  question). Delete (`Ui::deletePlaylist()`,
  `UiHost::playlistDelete()`): the page goes back to the Playlists view
  (`back()`, whose `showTop()` ends edit mode; the view's listing
  purges the other deleted playlists' files, up to 4 a listing),
  "Deleted" over the name
  with Undo (step 2c's call 15); the file gone, the view and "Can't read
  this playlist"; the fence or the card held, "Updating the library: a
  moment"; a delete that failed, the page read again when it may have
  changed and the amber "Couldn't delete it from the card", edit mode
  kept while the playlist still reads (step 2c's call 29). Cancel, or
  the dialog closed by a tab, deletes nothing (`[ui] playlists: delete
  0000002a: Cancel: kept`). **Its life**: from the pill's tap to its ✕
  (`Ui::endPlaylistEdit()`: the band whole again, the top bar back
  above the same rows), or the next way off the page: every
  `showTop()` (a tab, a push, back, `toRoot()`, `showLibrary()`, a
  language change, and the fence's, `g0`'s and `uil<n>`'s
  `resetLibraryTab()`) runs its edge (`Ui::playlistEditEdge()`, after
  the picker's), and so does `suspend()` (another screen) after the
  page's `leave()`: the editor is freed before the next page enters,
  and the page's entry still on the Library tab's stack gets the top
  bar's row back in its saved scroll, so it comes back plain with the
  same rows where they were (step 2c's call 31). The dark, a modal (the
  More sheet, the dialog, the rename pad, a toast) and the store's news
  keep it (step 2c's call 6): the news pass's `enter()` asks
  `Ui::playlistEditEntered()`, which keeps the ticks while the same rows
  stand in the same order (the doc's seq, lines and shown count, and
  its rows' digest, `playlistedit::rowsDigest()`: a move keeps the first
  three), clears them when they don't (`[ui] playlists: edit: ticks
  cleared (the playlist changed: ...)`), and ends edit mode when its
  playlist no longer reads (a console `Yd` or `Yu`, a re-read that
  failed); under a modal the band is left as it is and the page's
  `repaint()` makes it whole once the modal goes (the scroller's
  registers aren't behind the dark gate). A sheet or dialog answered
  after its editor ended under it does nothing: the dialog's answer
  goes nowhere (`LibraryPage::onDialog()`), and the sheet's owner, the
  page, falls through to a held row, of which none is held (the pill's tap and
  `uiYe` forget one, `LibraryTabPage::forgetHeld()`, and every sheet
  answer does, a dismissal too). Its lines: `[ui] playlists: edit mode
  off (0000002a): its X` (or "its page left (a navigation)", "another
  screen took the display", "its playlist isn't read"), `[ui]
  playlists: edit: Remove 3`, `edit: up`, `edit: all ticked (24 rows)`,
  `edit: the More sheet (Rename..., Delete playlist...)`, `delete
  0000002a "Road trip": asked`.
  **The playlist picker** (2026-12-09, the playlists design's step 2b
  and the owner's decisions D1-D3 of that day; `PageKind::PlaylistPick`,
  `LibraryPage`'s; its Ui side in `src/ui/UiPlaylistPick.cpp`; built and
  host-tested, not yet on a device). **Its ways in**: the hold
  sheets' + Playlist… (above), Now Playing's **Add to playlist…** (its
  navigation menu's first row: the Now Playing section) and the
  Queue's More… > **Save as a playlist…** (below), each in a sheet's
  answer; the console's `uiYq` and `uiYt`. The answer stashes the item
  in the store, its first 5,000 with its whole count and the line under
  the picker's title (`Ui::pickPlaylist()`: a container's name or a
  track's title through `librarytext::holdTitle()`, "Discovery, 14
  tracks", "Lanterns Over the Water, 1 track", made for the title's 274
  px, `uitext::kPickTitleW`; the Queue's "12 of 16 selected" or "Queue,
  16 tracks", stashed by `QueuePage` itself, then `Ui::pickStashed()`),
  and sets `pickDue_`; `Ui::route()` pushes the picker once the answer
  is done (`openPlaylistPick()`), so neither the answer's frames
  (`act()`'s 704 B) nor the item's line sit under its listing. Refused
  behind the fence ("Updating the library: a moment") and with no store
  (the amber "Couldn't save it to the card"), nothing stashed; no
  memory, `toast.no_memory`. **What it is**: a page, pushed on whichever
  tab asked, the tab bar keeping its tab's colour while the page is in
  the Library's violet (`Ui::accent()`: its ✕ and rule, a toast over it,
  the name pad from it; the owner's call 14). Its header: ✕ at the left,
  "Add to playlist" (Bold) and the item's line beside it when it fits
  whole, else under it; no crumb, no status line
  (`Ui::statusLineFor()`). Its rows: the **New playlist** row (the
  view's: [+], "New playlist" over "Name it, then add from any list",
  call 24) while a store is there, then this player's playlists in the
  list's `recent` order, the last added to first, then the rest A-Z
  (Library and queue's "Playlists"), each as the view's row with no
  chevron (a tap picks, it opens nothing), no heading, no A-Z rail
  (the list's thin scroll bar), no hold; with none, "No playlists yet" under
  the New row; with no list read (the card held, failed or answering
  none, no memory), "Nothing here". The list is read at its `enter()`
  and given back at its `leave()` ("the picker left"), the store's
  whatever the Library browses: under `uil<n>`'s made-up library the
  Queue's Save as a playlist… still opens it on the card's playlists
  (its gates are the store's, not `real()`: call 38). **The settle**: a
  touch that starts within `Sheet::kSettleMs` (300 ms) of its opening
  goes nowhere, `[ui] playlist picker: a touch right after it opened,
  ignored` (`Ui::route()`'s settle, the stamp taken once its listing is
  done): a double tap on what opened it would land on a playlist row,
  and a pick writes the card (call 34). A tab tap is routed before the
  settle and still switches. **A pick**: the row's tap sets the page's
  `pickAsk_` (its place in the list, `[ui] playlists: the picker:
  0000002a picked`), and once the page's event is done `Ui::route()`
  asks `Ui::playlistPicked()`: the add (`UiHost::playlistAdd()`,
  synchronous, its `[playlist]` line), the store's news taken, the
  picker popped whatever the add said (the canvas's pick: call 27), the
  page under entered anew (it reads the changed folder), then its toast
  (`Ui::playlistAdded()`): "Added 12 tracks to" or "Added 6 of 12 to"
  over the name with View and Undo (Overlays above); the amber "Already
  in: Kitchen", "Playlist full: 5000 tracks at most" or "A built-in
  track isn't in the Library"; "Can't read this playlist"; "Updating the
  library: a moment"; `toast.no_memory`; "Couldn't save it to the card";
  each timed from after the card work. **The New row** opens the name
  pad over it (`For::FromPicker`, Overlays above; `[ui] playlists: New
  playlist (the picker's)`). **Transient** (decision D1): a picker is
  only ever the top of the current tab, and its item lives only while it
  is. Every `showTop()` runs its edge (`Ui::playlistPickEdge()`, once
  the page shown has left, before the next one enters, beside the stats'
  and the search's edges): a picker on any other tab is popped there
  (`NavModel::popTopsOf()`, host-tested in test_ui_nav: never a root,
  never the current tab; `[ui] playlists: the picker left the Queue tab
  (no tab keeps one)`), and with
  no picker on top the stash is dropped (`[playlist] the stash given
  back (14 tracks, 56 B): the picker closed`). So ✕, a pick, the pad's
  Save, a tab tap (its own tab's too), Go to, a toast's View,
  `showLibrary()`, `toRoot()` and the search's way in all close it; a
  push over it replaces it (`Ui::push()` pops a picker on top first);
  a queue toast's View over a picker on the Queue tab goes back to the
  Queue at the entry (`viewInQueue()`); the fence, `g0`, a rebuild and
  `uil<n>` (`resetLibraryTab()`) pop it on any tab, its item being the
  old index's ids; `suspend()` pops it and drops its item (`resume()`
  shows the page under); the library update's memory check takes its
  item and pops it (`dropPlaylistPick()`, "The loop's pass"), and so
  does a stash that failed under it (the console's `uiYq` or `uiYt` over
  a picker). The dark keeps it, as a sheet and the pad (drawn at the
  wake: call 8), and the news pass and a language change leave and
  enter the same picker, its item kept (its line stays in the language
  it was made in: call 32). Opening it from the Queue ends selection
  mode (its push leaves the Queue: call 9). A picker pushed on a
  Library stack already 8 deep costs that tab its oldest page above the
  root (call 39: The pages' objects above).
  **The store's news**: a block can go while its page shows (the memory
  check's give-back, the console's `Yg`, `Yn`, `Ye`, `Ya` and `Yu`, an
  add or its Undo, a listing that promoted a cut write's tmp; since step
  2c an edit, a rename, a delete, the Undo of any change and the
  console's `Yx`, `Ym`, `Yr` and `Yd`), and
  `ListView` keeps the row count of its
  last `attach()`; no page's `update()` runs while dark or under a modal,
  yet the wake after a glance and a sheet's row that opens a modal draw
  the band at once. So the Ui reads the store's news once a pass, right
  after the stats' news (before the dark's return and the modal's check);
  again after the card tasks' pass (`Ui::dropSearchPages()`, so in the
  memory check's own pass and after the console's `Yg`, not at the next
  pass's `Ui::loop()`: that pass's input, routed before it, would meet
  the old layout, a row's press drawn blank); and on the wake
  (`Ui::playlistsNewsPass()`, `statsReattach()`'s way): a Playlists view,
  a playlist's page or a picker that shows is left and entered again (dark under a
  modal, drawn whole when it goes), its listing or its read made there
  and then, so its rows and rail are the new block's (`[ui] playlists:
  read again under the page (the playlists' news)`, `(the memory check's
  give-back)` or `(the wake)`). Every reader of a block
  takes none as no rows besides (`rowAt()`, the heading's draw,
  `rowName()`, `describe()`, `takePick()`). A name pad up over the
  Playlists view or the picker gives up the list it read, which the page
  now holds (`NamePad::disownList()`). A New playlist's Save, the pad's
  Save over the picker, a pick and the picker's give-back take the news
  themselves (the page they open or uncover reads anew, and the next
  pass's news pass would only read it again); an add's Undo reads it at
  once (`playlistsNewsPass("the add's Undo")` in 2b), before its answer's
  time starts. Since step 2c: an edit, a rename and a delete take theirs
  in their own acts (the store swaps the new file's doc in for the
  page's: no news for the page, only a list it freed is), and when the
  file changed or a write may have, the store closes the doc and the
  act runs the news pass itself, the page reading its file again under
  any modal before the answer's text (`[ui] playlists: read again under
  the page (an edit found the file changed)`, `(an edit's write
  failed)`, a rename's the same, `(a delete that failed)`); a change's
  Undo reads its news at once (`playlistsNewsPass("the Undo")`), but
  the picker's New's with that playlist's page shown, which takes it
  and goes `back()` (Overlays' toast above); the console's `Yx`, `Ym`
  and `Yr` close the doc instead of swapping it, so a shown page of it
  reads again at the Ui's next news pass and its edit mode is
  reconciled (A playlist's edit mode, above).
- **The Library's search** (the search canvas's letter grid, the owner's
  pick of its five keyboards, 2026-11-27, then on 2026-11-29 three more of
  them, the setting Output > Search keys choosing: below; built and
  host-tested, not yet
  on a device): two ways in, a magnifier at the left of the root's
  header (beside the segments until the view pill took their place: the
  pill's x 36-311 then) and the jump grid's last cell over a Library list (above). The keys
  are a page of their own, `SearchPage` (`src/ui/SearchPage.cpp`,
  PageKind `Search`: no list, no status line): ‹, the field (a magnifier,
  the query in Bold, its end after "…" when long, the caret; "Search"
  dim while empty) and, with a query, the count pill (the last finished
  work's count, grouped, with a chevron: its tap the results); under them
  the board's keys (the letters':
  A-Z, the space and delete at the jump grid's 7 x 4 places, drawn by its
  painter, `ui::paintKey()`; the others: below). A key that would leave
  nothing found is
  faint and does nothing (no press, no tick; on Smart it is left out, on
  QWERTY a finger on it shows, below), so a search never ends
  empty; a hold on delete clears the query. `lib/core/SearchLayout` holds
  the numbers and the hits (test_ui_library): on a calibrated panel the
  keys' and the root header's splits are the gaps' middles (every pixel
  of a key its own); with no correction saved they move right by
  `filtergrid::skew()`, for a panel that reads right as the lab's did. The
  engine is `lib/core/LibrarySearch` (test_library_search, against a
  brute-force oracle over nine libraries): an item is found when every typed
  word starts one of its words (an artist's name; an album's name and its
  artist line; a song's title, its artist and its album's name) and at least
  one starts a word of its own name, folded as the sort folds (`textfold`'s
  Full replacements: "pene" finds Pénélope, an apostrophe joins). The
  results are artists, then albums, then songs, each led by the names whose
  first word, or the word after a leading article, starts with the first
  typed word ("the" and "l" both lead with The Lantern Choir), in their
  lists' own orders, 500 at most and then "N more: add a letter to narrow
  them". They are `LibraryPage`'s `SearchResults` (its id the engine's
  generation: a page of another query shows nothing), the Library's own
  rows: an album's "Artist · 2001", a song's note and "Artist · Album"; in a
  title the first of its words a typed word starts is in the accent, as far
  as the longest typed word that starts it goes (one part a row, the line
  under it dim: "lan cho" lights the Lan of The Lantern Choir); an artist or
  an album opens, a song's bar plays its album from it (Play next and +
  Queue: the song), a hold gives its sheet; no top bar, crumb or rail.
  Memory: one PSRAM block (two u32 masks an item, four bitmaps, the ranked
  rows and the state: 188,656 B at 21,889 items) carved at the way in and
  given back once no Search or results page is left in the Library tab
  (`Ui::searchEdge()`, in `showTop()`); at a rebuild, the update's fence,
  its memory check when the new track table's block would not fit otherwise
  ("The loop's pass", the give-back), a synthetic library, any language
  picked (a compilation's "Various Artists" is the UI's words) and other
  search keys picked (below), its pages go too and the Library tab starts at
  its root (its segment kept). The work is resumable: the way in folds every
  name once (the masks: the first letters of each item's words, its leads;
  the letters show live meanwhile, a tap waiting for it), so a first letter
  answers from the masks alone, a longer query reads only the names its
  masks and the last relaxed set let through, and erasing the last space
  typed costs nothing. `update()` runs it about 8 ms a pass in steps of 32
  items; keys tapped meanwhile wait (4 at most) and are checked against the
  keys live at its end, when the keys whose look changed and the pill are
  drawn (the field at once; the phone's at the work's end: below). While it
  works, or keys wait for it, the page animates (`SearchPage::animating()`:
  the loop keeps its frame cadence), and the loop takes that for a list
  moving (`Ui::listMoving()`, a page with no list counting by its
  `animating()` too).
  The card worker starts nothing but the library update's build and drops
  any other step under way to 0 (a slice of the walk or the scan ends after
  its unit). The walk, the scan and a compaction then wait the input's 500
  ms of quiet. The loop's own card writes (a play's slot, the stats' saves,
  the queue's file, the Opus cache), Auto DJ's join and the listening stats'
  walk wait for the work's end. MEASURED-HOST at 20,000 songs (Apple clang,
  the native build's test_measured_host_20k_user_shape): the fold 4.5 ms in
  album order and 8.7-9.2 ms interleaved, a first letter 0.1-0.25 ms, a
  second 0.6-4.4 ms (the slowest the "h" of "th", interleaved); the device's
  figures are `uiQb`'s to take.
- **The search keys** (Output > Search keys: `lib/core/SearchBoards`'
  four, saved as `ui`/`search_keys`, schema 7: "NVS: the rules"; the
  letter grid the default; the canvas's letter slider left out, too small
  a target on this screen). The row sits under Language, a keyboard drawn
  in its icon's place; a tap takes the next board, and a search left open
  closes (`Ui::setSearchKeys()`, `dropSearch()`: its page was drawn for
  the board it opened with, and the engine types that board's keys). The
  board lives in `SearchPage`'s last byte of padding. The page draws the
  board's band from `SearchLayout`'s sections (test_search_keys: every
  pixel of every key on a calibrated panel, each key's centre on three
  uncorrected ones, QWERTY's on two: on the lab's its key or the next,
  below), the header the same on all four:
  - **Phone** (`searchlayout::phone`): the best match as a list row
    (y 72-113; empty, "Tap each letter's key once" over "G L A is 4 5 2"),
    then 4 x 3 keys, 76 x 38: 2 ABC to 9 WXYZ (the digit Small in the
    corner, the letters Bold under it), delete, **Clear** (at once: a work
    under way and the keys waiting go with the query) and the space
    over two columns. No key for 0 or 1: a name's digits match no key. The
    engine's phone mode (`Search::setPhone()`, set at every `open()`)
    takes '2'-'9': a word starts with a typed word when each of its first
    letters is on the matching key, and a key is live when one of its
    letters is (`phoneLetters()`). The field shows `spell()`: each typed
    word as the letters of the first word of the best match it starts
    ("452" is "gla"), drawn first when the work ends (the field as it
    was until then; a header drawn again while the work runs shows the
    digits: at a toast's end, and when the page is drawn whole, entered
    again after another tab or a dialog over it answered, or at the
    wake, the work having waited meanwhile); the results' title too.
  - **Smart** (`searchlayout::smart`): only the live keys, the letters in
    order and then the space and delete, in the largest cells their
    count allows (up to 4: one row of 80 x 42; 8: two; 14: 2 x 7 of 44 x
    42; 21: three rows; else the letter grid's 4 x 7 itself), at the
    band's bottom; the rows they leave show the first results, as list
    rows. Its places move with what is live, so the band is drawn whole
    at each work's end, its keys first (the next tap needs them), then
    the result rows.
  - **QWERTY** (`searchlayout::qwerty`): the best match on a line (y 72-94,
    the canvas's: its kind's word on a chip, then the title as found and its
    line, all in Small; empty, the hint; a tap opens it, as a result row), a
    rule, then four 36 px rows (q to p, a to l, z to m and delete, the
    space). A finger slides from wherever it lands on the key rows, on a key
    or not: its key is the nearest in its row within 20 px, none further (as
    left of x 28 on the last two rows: nothing shows there, and a lift types
    nothing), y 46-95 counting as row 0 once it slides (a slide starts only
    on the key rows, y 96 on: a Down is the header's above y 72, the line's
    at y 72-94, nothing on the rule at y 95), and a letter under it shows in
    a bubble (52 x 56, over the header for row 0) with a tip pointing at it;
    lifting types it if it is live (a dead one shows on a ROW_SEL plate, its
    bubble BTN and DIM, and types nothing). The canvas's bubble also said
    how many lifting would find, and its line showed the best match with
    that letter: both are left out, the engine knowing only whether a letter
    finds something (each key crossed would cost a work, and the board's
    keys must stay the typed query's). The touch is `Input::grab()`'s (a
    drag past 2 px, never a hold), so the key follows the finger at once;
    delete, live, keeps its hold. Each move draws again only what the old
    and the new key and bubble cover (two boxes that share no row, a
    letter's and the space's, one after the other), in the header's, the
    line's and the key rows' strips, the strip clipped to those columns (the
    line's and the key rows' from 4 px left of them, so the next piece of
    the line's text erases a glyph's ink past its advance as a whole paint
    does; only the columns pushed); while a work runs the line goes whole
    (blank: its best match is the work's). With no touch correction saved
    its right half has little room (o's centre reads as p on the lab's
    panel, the right 13 px of m as delete): test_search_keys pins it; a
    saved calibration ends it (on a panel that reads true too: Save, though
    it says there's no need).
  A result row (the phone's, the smart keys', QWERTY's line) opens its
  artist or album as the results' rows do; a song's opens the results
  with its row's bar open (Play, Play next, + Queue: the previews are the
  results' first rows, `Ui::openSearchResults(row)`; the list opens at
  its top, as any first visit, so under the Library's status line, a
  148 px band, Smart's third row's bar opens 20 px under it). Unlike the
  results' rows, a result row takes no hold (`Input::noHold()` at the
  Down): a long press there is a tap. The previews,
  in LibraryPage.cpp beside the results' `drawFound()`: `drawPreviewRow()`,
  the results' rows at the band's full width (a results list longer than the
  band is 312 wide, beside its scroll bar), an album's cover place left the
  placeholder (no cover looked up while keys are typed) and nothing marked
  as playing; and `drawPreviewLine()`, QWERTY's line: the title as found,
  " · " and its line, DIM, after its kind's chip, all in Small from x 8
  to 312. They are ranked for (`Search::rank(n)`, 1 to 3 rows: a walk of each
  kind's view up to the last row asked for, a few us on the host when the
  first rows come early; on the device, ESTIMATED, about 0.1-0.2 ms when an
  artist leads and up to about 6-12 ms when only songs by late-sorting
  artists match, not yet measured) at each work's end and at a repaint,
  while the keys page shows, and only when fewer are ranked: rows ranked for
  the query are its first rows, a results page's whole rank among them, so
  the keys page never cuts them. The way in's fold ending with every letter
  live, as drawn, draws nothing. The phone's work measured on the host
  (MEASURED-HOST, interleaved at 20,000 songs): a first key 0.12-0.16 ms, a
  second 0.8-2.5 ms, against the letters' 0.25-1.1 ms on that run's prefixes
  (2-3 times; the letters' figures above are another run's). A double tap on
  a song's preview row closes the bar its first tap opened (the second lands
  on the results' same row); no settle guards it. Not yet on a device: how
  each feels by hand, QWERTY's slide above all.
- **The Queue** (spec §6.4, mockups 16-18, with the grafts): opened on the
  playing track (tinted, on top; there again with no row open when the
  queue changed while you were away); the header's summary "4 of 16 · 12
  up next · 49 min" (`QueueView`: the lengths are learned as tracks play
  into a `DurationBook`, 2 bytes a track in PSRAM, reset with the library;
  "49+ min" while some are unknown; "4 of 16 · 49 min" when the long one
  doesn't fit beside Edit, then "4 of 16": the position is kept first); a tap on the title goes to the playing track,
  the top, the end in turn; a row's bar **Play now / Play next / Remove**.
  **After an add in the Library** (Play next, + Queue) the next visit
  scrolls to the first added entry and highlights what was added
  (`AddedMark`: every entry's key only grows, so what came since the first
  add is every key from that one's; the visit clears it, a Play in the
  Library clears it, the toast's View does the same at once; Auto DJ's
  entries, whose keys are higher too, are never marked nor scrolled to:
  `queueview::QuietKeys`, `Ui::djKeys()`). An entry Auto DJ added carries
  its small **DJ mark** at the right of its row, dim (an amber "!" wins:
  one mark a row), from `UiHost::autoDjMarked(key)`: the keys of its
  last 64 picks, in RAM only (none after a reboot), carried across a
  library rebuild's read-back by their positions (`autodj::MarkCarry`:
  none when the queue's size changed). **Selection
  mode** (Edit, or a long press: that row selected): ✕, "2 selected of
  16", **All**/None, and a bar under a shorter list band: **Remove N**
  (red, wide enough for "Remove 16"; a bigger count drops the icon, never
  the number; since the playlists' step 2c, 2026-12-09, one past 132 px
  in Bold is drawn in Small, so German's "5000 entfernen" shows whole:
  `editbar::drawRemove()`, which a playlist's edit bar shares), **Play next** (the selection after the playing entry, in queue
  order), **More…** (Clear... until the playlists' step 2a, 2026-12-08;
  a plain button now, BTN and TXT, its sheet's danger its last row): a
  sheet titled "3 of 16 selected" ("Queue, 16 tracks" with none ticked)
  of **Save as a playlist…** with its count ("3 tracks"), "Clear up next"
  (keeps what plays and what played) and "Clear queue" (red: stops; a
  dialog with a red Clear asks first). Save as a playlist… stashes the
  ticked entries in queue order, or with none ticked the whole queue
  (`UiHost::playlistStash()`, with the picker's line, "3 of 16 selected"
  or "Queue, 16 tracks"). In 2a it opened the name pad over the Queue
  at once, its Save making the playlist, ending selection mode and
  toasting "Added 3 tracks to" over the name, View opening it, a
  cancelled pad keeping the mode and its ticks. Since the playlists'
  step 2b (2026-12-09) it opens the **playlist picker** instead (the
  Library section above; `Ui::pickStashed()`, pushed once the sheet's
  answer is done: the row is a leaving one, `Ui::sheetLeaves(0)`): its
  New playlist row names a new playlist of them (View only; View and
  Undo since step 2c), a playlist
  takes them at its end (View and Undo). The picker's push leaves the
  Queue, which ends selection mode, so its ✕ comes back to the Queue
  without the ticks (the owner's call 9); its log `[ui] queue: Save as a
  playlist: 3 selected: the picker`. With entries ticked, a queue changed under the sheet saves
  nothing (selection mode ends, the double buzz; with none ticked the
  queue as it is now is saved); behind the fence, the fence's note; no
  store, the amber "Couldn't save it to the card". Every edit has Undo on its
  toast (a playlist made or added to is no edit of the queue: an add's
  Undo is the playlist's, and since step 2c the picker's New has the
  playlist's too, which deletes it while it is as made; in 2b a new one
  had no Undo). A track that
  failed keeps an amber "!" (`KeyRing`, the last 16 entries by key). Empty: "Your queue is
  empty", Open Library, Shuffle all (the whole library from a random
  track, shuffle on, one edit whose Undo puts the mode back too:
  QUEUE-MODES.md sections 2.5 and 2.6), or **Auto DJ** in Shuffle all's
  place while the card has a usable Auto DJ index (below).
- **Output** (spec §6.6, mockups 19-21, with the grafts; a list, so it
  scrolls): the **Bluetooth card** (two rows; `OutputModel`'s view of the
  link and the session: No headphones paired [Pair new headphones], Not
  connected [Connect, Forget], Connecting... try 2 of 3 [Cancel], Looking
  for SPYDRONE... [Cancel] (the back-off, or a connect with none
  remembered), Not connected with "They'll reconnect / when switched on."
  beside [Connect] (resting: no spinner, not amber; red, with "Back in
  range? / Tap Connect.", if they dropped while the output: they rest
  then only after the whole back-off),
  Pairing... [Cancel], Connected "SBC 44.1 kHz, 175 ms" [Disconnect, "...",
  the volume chip], Couldn't connect [Try again, Forget] (a pairing that
  failed: [Try again, Connect], the headphones remembered before; none
  remembered: [Try again, Pair new]), Lost [Cancel]; a spinner while under
  way. Connected, Forget is not beside Disconnect and the volume: "..."
  opens a sheet (Disconnect, Pair new headphones, Forget in red, which
  asks in a dialog). Elsewhere **Forget takes a second tap within 3 s**,
  the button turning red, "Tap again"; a tap on the card makes it the
  output, connecting first), the **speaker card** (its own volume chip;
  "Here until SPYDRONE connects" while they're on their way, "Waits for
  SPYDRONE" when that doesn't fit; a tap moves the output, pausing
  first), the **line-out** row
  (the 3.5 mm / RCA module's place, not fitted yet), **Pair new
  headphones** (the **Pair** page: "Searching" (for 2 min, or until the
  screen goes off, then "Search again", a tap on it), the audio devices found,
  their kind and 4 signal bars, in the order found so no row moves under a
  finger; a tap pairs, after a confirmation when it replaces the
  remembered pair, and goes back to the card), **Equalizer** (the preset
  under it; its page: Preset, a row a band with [-] the gain [+], Level:
  [EQ.md](EQ.md) section 8), **Haptics** on/off (the
  input layer's saved setting), **Screen off after** and **Brightness**
  (the screen policy's; the value in a pill, a tap takes the next choice,
  saved), **Touch when off** (the same way: Nothing, "the power button
  wakes it" / Wake, "a tap wakes it" / Track, "a tap shows the track";
  its icon the dark screen with a fingertip on its corner, a ring around
  it when a touch there does something; from the next touch on an off
  screen), **Turn off when idle** (the idle power-off's, the same way: 10 /
  20 / 60 min / Never, a power symbol), **CPU speed** (240 / 160 MHz, a
  chip, "Smoothest lists, dancing" / "Slower lists, saves a little"; a
  restart, asked first) and **Bluetooth power** (Low / Normal /
  High, signal bars), **Touch calibration**, **Language** (a globe, the
  language in use in its own name; its page lists the ten: above),
  **Search keys** (a keyboard, the board's line and its word in the pill:
  Letters, Phone, Smart, QWERTY; a tap takes the next, and a search left
  open closes: the Library's search, above), the
  **Library** row (the
  tracks, where their names come from, Rescan tags: METADATA.md 3.3.6),
  **About** (battery,
  storage, the library ("19,410 tracks, 600 artists, 1500 albums"; where
  the three counts don't fit, the tracks and the albums), the headphones,
  the CPU speed and Bluetooth power,
  memory, **Device info** (below), the version (under the commit's date
  and the ELF's hash: [Versions](#versions)), the licence and the source
  URL (GPLv3 section 5(d); UiText's texts, measured by test_ui_library),
  and "Show the tips again"). The tab bar's Output icon is amber while a connection the
  listener asked for is on its way, and while the link looks for them; the
  plain icon while the search rests (`tabbar::outputFor()`, host-tested).
- **Auto DJ** (the engine and its rules: [AUTODJ.md](AUTODJ.md); the
  user's D4 and D6): what the UI shows and says of it is
  `lib/core/AutoDjView`'s, host-tested in `test_ui_autodj`;
  `app/AutoDj::view()` fills `AppState::autoDj` (an `autodjview::State`:
  on, the settings, the strictness as it acts, whether the card's index
  is usable, its state and coverage, what holds Auto DJ, its appends)
  every pass. Nothing in the UI's Auto DJ code starts playback or touches
  the output or the volume, but the two taps that play on purpose (the
  empty states' button and Auto DJ from here); switching on never plays,
  and B stays inert on an empty queue.
  - **Now Playing's "..." row** (above): `rowState()`: **Off**; **On**;
    **Waiting** while Repeat One or the sleep timer's End of queue holds
    it; **Paused** after 3 of its picks in a row failed to play. A tap
    opens Auto DJ's page (below); Now Playing's "DJ" switches it in place.
  - **Auto DJ's page** (`PageKind::AutoDj`, `AutoDjPage`; a list like
    Language's, no icons), over Now Playing: the playback menu's Auto DJ
    row pushes it on the Now Playing tab, and its ‹ goes back there (a tap
    on the tab too). It draws in its tab's accent, Now Playing's coral
    (`Ui::accent()`): the header's rule, the switches, the values, the
    mood filters' editor. Until 0.16.0 it was **Output > Auto DJ**, in the
    Output tab's blue, reached from a row of the Output root under
    Equalizer (its icon and a line, "On · Follow the vibe", "Off"; the
    owner's call, 2026-12-06, moved it to the menu that already showed its
    state). The page's rows:
    - the switch ("adds a track as the last one starts");
    - **Anchor**, Follow the vibe or Stay on seed: its value right of the
      title in the accent, its hint under it, or the value on the second
      line in the hint's place when it doesn't fit beside; a tap swaps;
    - **Match strictness**, "55% or closer": a tap takes the next step
      (55, 60, 65, 70, 75, then 55). The row shows the strictness as it
      acts: an index whose own floor is above the setting shows that
      floor (`shownFloor()`), and a tap steps from what is shown
      (`tapFloor()`), so no tap is dead;
    - **BPM continuity** and **Harmonic mixing**: switches, off by default;
    - a **status** row that is no control (`statusLines()`): the
      coverage ("19,000 of 19,410 tracks have neighbours" over "BPM 92%
      · key 88%"); an index found but not joined ("Auto DJ index: 19,410
      tracks" over "read when Auto DJ is switched on"); "Reading the Auto
      DJ index…"; why there is none over "picks are random" (no index,
      failed its checks, can't read it, not enough memory, too many
      tracks); while held, why it waits ("Waiting: Repeat One is on",
      "Waiting: sleep timer set to End of queue", "Paused: tracks failed
      to play").
    Without a usable index the four settings are dim with "needs an Auto
    DJ index" under each, and a tap on one gives that note; the switch
    and the status stay live. A value that can't sit beside its title
    (Match strictness's in de, es, it and pt) takes that line instead,
    dim or live (`uitext::autoDjSecondLine()`), so every language shows
    it. Each change is saved once the taps rest (NVS `autodj`, schema 4,
    `app/NvsLater`) and applies from the next pick. Switched on here with nothing queued and a usable
    index: the toast "Auto DJ on: it follows the next track you play",
    and nothing starts.
  - **The empty states' button** (Now Playing's and the Queue's):
    [Open Library] [Auto DJ] in Shuffle all's place while the card has a
    usable index and a library (`emptyButton()`); without one, Shuffle
    all stays. A tap (`Ui::autoDjStart()`): a random library track the
    index knows plays as a new queue, Auto DJ on, a session seeded by it.
    Auto DJ off, nothing is joined yet: up to 8 library tracks are drawn
    and each looked up in the index's path map (`Driver::surpriseTrack()`),
    and the join follows the Play. Its toast, "Auto DJ: <title>", has
    Undo: the queue as it was and, when this tap switched Auto DJ on,
    Auto DJ off again (`Ui::autoDjToast()`). None found: the note "Found
    no track with Auto DJ neighbours: try again" (another tap draws
    again); the index gone since the button was drawn: "Needs an Auto DJ
    index: a transfer to the card adds one"; behind the library update's
    fence, "Updating the library: a moment".
  - **Auto DJ from here** (the Library's long-press sheet, its first row
    on a track the index knows: above): the track plays as a new queue (a
    one-track Play), Auto DJ on, a session seeded by it; its toast, "Auto
    DJ from here: <title>", has the same Undo.
  - **The Queue:** the DJ mark; no "added" mark and no badge flash for
    Auto DJ's appends: `badgeFlashes()` takes the appends since the last
    pass (`State::adds`) off the growth, so the listener's add in the
    same pass still flashes.
  - **Toasts** (`newsToast()`, from `AutoDj::takeNews()` after its step;
    one a pass, the most pressing first): the failure pause, an amber
    note, "Auto DJ paused: tracks failed to play"; a finished queue's
    cued pick, "Auto DJ: the next track is ready, press play"; a
    session's first pick random because its track has no row, "This
    track has no Auto DJ neighbours yet: the next track is random"
    (Follow the vibe) or "...: the first pick becomes the seed" (Stay on
    seed); "No Auto DJ index: picks are random", once a switch on or a
    boot (each Play is a session, so once a session would repeat it at
    every album's end); under a mood filter, below those
    (`NewsWatch`, docs/MOOD-FILTERS.md 4.5): "Only 37 tracks fit: they
    will repeat" (amber, its count main.cpp's `fewCount()` of the view at
    that moment), "Plays once, then the filters apply" and "No close
    match: any track that fits". A pick the queue refused says nothing.
    **They wait while a toast with Undo is up** (`Ui::djNews_`, an
    `autodjview::NewsWait`, host-tested: a pick lands about half a second
    after a one-track Play starts, and would take its Undo off the
    screen); the failure pause doesn't wait. **All of them wait while the
    mood filters' editor is up**, the failure pause too, and Auto DJ's
    editor closed on a change drops the filter's own that waited (the
    change says its own). What waited and the next take make one toast;
    a Few or Jump it outranks waits for that toast to go, then shows. A
    tap on Undo drops what waits but Few; Auto DJ switched off drops it
    all. When a pick takes
    the listener's undo (`appendQuiet()`, above), main.cpp calls
    `Ui::queueUndoDropped()` and the Undo toast goes (`[ui] the Undo toast
    went: Auto DJ's pick took the undo`).
  - **UiHost's Auto DJ calls** (main.cpp's `MainUiHost`, into
    `app/AutoDj`): `autoDjSetOn()`, `autoDjSetMode()`, `autoDjSetFloor()`,
    `autoDjSetMatch()` (applied, saved, logged; true when changed);
    `autoDjSetMoods(q)` (the same, returning the tracks that fit, counted
    at once: the editor's count) and `autoDjMoodSettled()` (the editor
    closed on a change: 1 to 50 fitting, or a queued pick outside it
    that plays once, said);
    `autoDjStart()` (the button: `autodjview::Started` Played, NoTrack,
    NoIndex or Refused, Refused behind the fence or with no memory);
    `autoDjFromHere(track)` (false behind the fence or with no memory);
    `autoDjHasNeighbours(track)` (the sheet's first row);
    `autoDjMarked(key)` (the DJ mark). Into the UI, main.cpp calls
    `Ui::autoDjNews()` and `Ui::queueUndoDropped()` after Auto DJ's step
    (the loop's pass, above).
- **Device info** (Output > About > Device info, `PageKind::DeviceInfo`,
  `DeviceInfoPage`): what the boot screen used to list,
  and a little more, one row each, a label (Small) over its value (Body,
  or Small when Body doesn't fit), no icons: Board, Power chip, IMU, Chip
  (model and revision), CPU (the clock now), Flash, PSRAM (its size and
  free part), Last reset, Battery (level, voltage, charging), Library (the
  storage, its tracks and where their names come from: the Output tab's
  Library row's count and its shortest form, "SD, 19,410 tracks, 99%
  tagged"; behind the library update's fence the count from before it and
  "updating..."), RAM free (internal: now, the lowest since boot,
  the largest block), Uptime, Firmware (the version) and Build (the
  commit, its date, the ELF digits). The facts come from the host
  (`UiHost::deviceInfo()`: main.cpp's `deviceFacts()`, the battery read
  from the power chip each time), the texts from `deviceinfo::value()`
  (lib/core/DeviceInfo, host-tested; test_ui_library measures every row
  with the widest facts). Like About, it asks again every 3 s while it's
  open and redraws the rows that can change (`deviceinfo::changes()`) in
  place, only those on screen. The boot log's `[diag]` lines are the same
  rows' texts, Board to RAM free (the version and the build are in the
  banner above them).
- **The boot screen** (ui/BootScreen; lib/core/BootLayout): from the
  start of `setup()` until the UI starts (3 s at least; about 20 s on a
  new card's first boot, while the library is built), the mStream logo
  centred (240 x 47 px at y 80) and the player's version under it (Body,
  centred on y 150, Small for a long dev version). The rescue hold's line
  at the bottom comes later: once the UI is made, at the end of `setup()`
  (after the library, so up to ~20 s on a new card's first boot), which is
  also when a hold starts to count (the glass's events are read in
  `loop()`); the screen then stays at least 1.5 s more. The logo is
  mStream's own (tools/art/mstream-logo.svg, the web app's), navy on
  white there; on the dark screen the bars of its "m" keep their two
  blues (#6684B2 outside, #26477B in the middle) and the word is white
  (col::TXT). tools/make_logo.py renders it with Pillow (the paths'
  curves flattened, each part filled 8x8 supersampled and averaged) into
  three parts and a coverage per pixel, run-length coded a row at a time
  (lib/core/LogoArt, ~2.2 KB of flash; RGB565 would be 22 KB): a byte is
  a run of nothing, a run of a part wholly covered, or one edge pixel and
  its coverage in 32 steps. `rleimage::Reader` reads a row into codes, a
  `Palette` (each part blended into the background at every coverage,
  byte-swapped for the panel: 264 B) turns them into a 240-pixel row on
  the stack, and each row is pushed: a few ms in all, logged as `[boot]
  the boot screen: ...`. `BootScreen::begin()` loads the UI's fonts
  (`Fonts::load()`, ~26 KB of PSRAM glyph tables since I18N.md's phase 1,
  ~9 KB before) so the version is in DejaVu. That puts them ahead of
  libmad's block in PSRAM, ~26 KB further up: still in the fast lower
  2 MB, where every offset tried decoded the same
  ([Audio pipeline](#audio-pipeline); RESAMPLER.md section 10d).
- **States** (spec §7): no microSD card (and no music on the flash
  fallback): the Library, and the Queue and Now Playing while nothing is
  queued, show "No microSD card" (or, when one is in that doesn't mount,
  what it is: "This card is exFAT", "... NTFS", "This card uses GPT",
  "Can't read this card": [Storage](#storage)) and **Try again**, which looks for a card
  (`LocalStorage::probeCard()`, never inside an LCD hold) and restarts the
  player to use it (the backend, the library and the queue were set up on
  the flash); no automatic re-check (an SD init with no card could hold
  the loop). A card without music: "No music found", Try again walks
  /music again (the `g0` path; a session with no card jobs restarts instead, the
  queue saved, since only a boot asks again). A track that can't be played: an amber
  note ("Skipped 07 - x: can't play it", or for a refused sample rate
  "...: 96 kHz isn't supported" / "...: needs the 240 MHz CPU speed", from
  `PlaybackController`'s failure record) and its "!". The headphones lost while playing: paused,
  a long buzz (80 ms), and the dialog of mockup 23 ("SPYDRONE
  disconnected. Paused, so the speaker doesn't suddenly play out loud.";
  a name too long for the title goes into the body; the reconnecting as a
  live line: "Trying to reconnect: try 2 of 3", then "Looking for
  them...", and after the whole back-off "Stopped looking: Play tries
  again"; the title beside the icon has 236 px, "Headphones disconnected"
  whole), Use speaker (paused: B plays) or OK; from a dark screen
  its first touch only answers the wake (the pocket rule); it closes itself when they're back, and whatever it was
  over (the coach cards too) is drawn again. A play that waited for the
  headphones and failed: a buzz and the dialog "Couldn't reach SPYDRONE"
  (no icon: the title has its whole width; a name too long goes into the
  body), "Are they on, out of the case, and not connected to your
  phone?", Play on speaker (in Small: 4 px too wide for its button in
  Body, which the Dialog now does for any such label) and Try again; it
  closes itself when they connect after all or the speaker becomes the
  output. A Library Play or a Queue Play now that waits says so in its
  note ("Waiting for SPYDRONE: One More Time"). Now Playing with nothing
  queued: "Nothing playing", Open Library, Shuffle all (or Auto DJ in its
  place while the card has a usable Auto DJ index: above). It is drawn
  when it or the card changes, not on every pass: `update()` keeps in
  `drawn_` what it drew (no card, the card's kind, the Auto DJ button,
  the mood fit) and compares this pass's with it. In 0.14.0 a second
  `noCard`, `emptyState()`'s result, always true, hid the card's: with a
  card in, every lit pass redrew the whole state (about 130 KB over the
  bus the card shares, about 38 ms), so the loop ran about 16 passes a
  second there instead of 120 to 140 (touches read about 8 times less
  often) and the boot's Auto DJ join took 5 to 6 s instead of under 2 s.
  `emptyState()` returns nothing now, and
  `-Werror=shadow=local` stops the slip itself ([Build
  notes](#build-notes)). Owed to the 0.15.0 release notes (feature
  branches never edit `.github/release-notes.md`), a line in their
  style: **An empty Now Playing no longer redraws itself all the
  time.** Since 0.14.0, Now Playing with nothing queued and a card in
  drew its whole "Nothing playing" screen again on every pass while the
  screen was lit: touches on that screen were read about 8 times less
  often, and Auto DJ's join at a start took 5 to 6 s instead of under
  2 s. It is drawn once again, and again only when it changes. (MEASURED
  on the Core2 on 2026-11-20, the spare card, an empty queue, Auto DJ
  on, nothing playing, the same console script on both builds: #61's
  merge without the fix (985f4a9) logged 261 slow passes of about 39 ms
  between `[ui] up` and `[ui] dark`, its loop ran 16 passes a second
  while the join ran, and the boot's join took 5,332 ms; the fix
  (4b1b602) logged 2, one at each of the script's faked state changes
  (uiFn, uiF0: the redraw a change owes), ran 123 to 140 passes a
  second, and joined in 1,642 ms. Main's idle boots before #61 (89188f4,
  987216f) joined in 6,230 to 6,367 ms. The glance, a touch on the dark
  screen, wasn't brought up on the device: the host harness covers it.)
  With nothing
  queued B's click is inert, Auto DJ on or not (A's and C's still step the
  volume): a short double buzz instead of the tap tick
  (`ButtonPolicy::Transport::idle()`; the input layer plays the buttons'
  feedback once the policy has acted).
- **Dance** (the dancer's box, the beat and the dancer's name around it; no
  tap zone at the bottom, which sat over BtnC).
- **Album covers** (`ui/Thumbs`, with the host-tested `ThumbCache`,
  `ThumbScaler`, `JpegInfo`): a page draws a cover with `get()`: the
  thumbnail, or the placeholder and a request. Where they come from, first
  that works: the **PSRAM LRU** (64 small, 6 large: ~315 KB), the
  **transfer's thumbnail** when the index says the album has one
  (`/.mstream/thumbs/<h>/<8 HEX>.565`, MPTH v1 keyed by the album folder's
  path hash, read only: docs/METADATA.md 2.14), the **card's
  copy** (`/.player/thumbs/<h>/<hash>.565`: both sizes of one cover, 21.6 KB,
  8.3 names in 16 subfolders since a FAT folder is searched entry by entry;
  what the next boot finds), then the **cover image**, decoded once into both
  sizes (40 x 40 for the lists, 96 x 96 for Now Playing: TJpgDec shrinks
  by 1/2-1/8 while decoding as far as the larger allows, then a box filter
  on a centred square) and saved as the card's copy. A **progressive JPEG**
  (TJpgDec reads baseline only; one of six covers on the test card) or a
  damaged one keeps the placeholder, is logged once, and gets a
  header-only file so the next boot doesn't try it again. Requests are
  served newest first, and only the last 24 are kept. **When a list comes to
  rest, the requests of the rows it passed go** (2026-11-27:
  `Thumbs::dropUnshown()` at a motion's end, `ThumbCache::keepWanted()`).
  Kept: the albums of the rows that hold a sprite, on screen or beside the
  band (`Page::showsCover()`), and the cover of what plays. Each of the
  others was a card read after the list had stopped, of a cover nobody was
  looking at, and it took one of the 64 slots from a cover somebody had
  looked at. **When one arrives it is painted where it shows**: Now
  Playing's cover; on a list, into each row sprite that holds the album,
  and where the row is on screen its 40 x 40 is pushed alone
  (`LibraryTabPage::thumbReady()`, `ListView::patchRow()`). Before, the row was
  rendered and pushed whole, and the rows kept beside the band were
  forgotten at every arrival (they held the placeholder), to be rendered
  again: by the first frame of a swipe that came before they were. On the
  owner's Core2 (the Albums list of its 19,671-track card, one scripted
  session on both builds, a fresh boot each): after the rail's scrub from
  top to bottom 24 covers were loaded before and 4 after (20 requests
  dropped); over five flings caught and pulled back 59 and 30, with 23
  covers pushed out of the cache before and none after; over the whole
  session 170 and 77 (105 and 12 pushed out). The loop's covers step took
  9.3 ms at most before and 1.7 after (25.3 and 8.2 with an MP3 decoding).
  The rail's scrub itself is as it was (48 bands in 3.18 s, a band 52.4 ms
  and 52.5), and a fling at the cap (67.9 and 68.0 frames a second).
  Screenshots read back from the panel showed a cover patched in its place
  on a scrolled list, and one painted into a row kept off screen there when
  the row was dragged on, the same to the pixel as the band drawn again
  whole. **Why a worker task, not work in the loop's idle time**
  (the card worker since METADATA.md's N10, shared with the card's walk and
  scan, its covers handed first: above):
  a decode takes 125-300 ms, and TJpgDec can't stop part-way and carry on
  later (its entropy decoding runs through the file in one call), so the
  loop would stop answering the finger for that long. The worker runs on
  core 1 below the decoder (2), **level with the loop (1) while nothing
  moves** and at **priority 0 the moment a list moves** (a job is never
  started then, but one may be under way), so no frame waits for it. (At
  priority 0 throughout, as first built, it shared what the loop and the
  decoder left with the idle task: on the device, while an MP3 played, a
  200 x 200 cover took 0.6-1.5 s and Discovery's 650 x 565 one 2.6 s;
  level with the loop, 0.36-0.56 s and 1.1 s. Decoding at 1/4 or 1/2 for
  the 96 px size costs more than the spike's 1/8, which skips the IDCT.)
  Its card reads are 4 KB each (while it
  holds the SPI bus or the FAT lock, priority inheritance lifts it, ~3 ms);
  and **no new job starts while a list moves**. **Its RAM:** a 7.5 KB stack in
  internal RAM (a task that reads the card or the flash can't have its
  stack in PSRAM), only while it lives: it is made for the first job and
  ends after 3 s without one, or at once while the headphones' radio link
  is being set up or a link waits for its AVRCP (the walk's paragraph in
  [Library and queue](#library-and-queue)).
  It drives lgfx_tjpgd itself with its 3.9 KB work pool **in PSRAM**
  (M5GFX's `drawJpg()` mallocs it, in internal RAM:
  with Arduino's File buffers, the spike's 8.6 KB), and reads with POSIX
  calls (no stdio buffer); the JPEG is streamed (its header walked at
  offsets by `jpeg::parseFile()`, TJpgDec fed from a 16 KB buffer: it was
  read whole, up to 2 MB, before METADATA.md's N10), and the scaler's sums
  (~170 KB while decoding) and the job are in PSRAM. `ui` prints the
  cache (with the requests waiting, and those dropped at a list's rest),
  the decodes (mean and max ms), failures, the worker's stack
  high-water mark and the lowest internal RAM free during its jobs; each
  decode logs `[thumb] <path>: WxH at 1/n, 40 + 96 px in N ms (read R,
  decode D, card copy W)`; console `uiT` decodes every cover again this
  session (the card's copies are rewritten), for those timings. A cover
  replaced under the same name keeps its old thumbnail until
  `/.player/thumbs` is deleted.
- **A track's waveform** (`app/Waves`, Library and queue above) is the covers'
  lane: the card worker's step, at priority 1, none while a list moves or the
  screen is dark, and Now Playing the only one asking, by the track's path
  hash. What it costs:
  - **The worker:** the file opened, 4-5 slot reads on a card of 20,000 tracks
    (18-19 at most: WAVEFORM-INDEX.md 6), closed, the bars reduced: about 20 ms
    (ESTIMATED; `gw?` prints the job's mean and maximum). On its stack about
    2 KB at the open, 3.6 KB with the SD driver's log line, ESTIMATED from the
    image; `wave::reduce()`'s 496 B come after the last read. In PSRAM the job,
    4.9 KB with its FIL of 4.1 KB, made when a root first names a file and kept,
    so no open fails for want of memory.
  - **The loop:** at a track change or a repaint, Now Playing walks the track's
    path in PSRAM for its hash (`wantWave()`: a frame of 560 B, the path's
    512 B, not inlined: `update()`'s stays 240 B); `Waves::loop()` takes the
    answer in (a copy in PSRAM, the object 352 B with the Ui). No card read on
    the loop but at a remount, or when a read of the root the card failed is tried
    again: the root read again (about 3.7 KB of stack,
    ESTIMATED, `AutoDj::remount()`'s path; a Root and 1,024 B of scratch in
    PSRAM, for the moment).
  - **The bus:** a playing second pushes the text row, 5,120 px, where the band
    was 7,040, and what it moved of the playhead, on the whole second: 210-315 px
    of the strip from 52 s up, in a hold of its own. A whole strip is 6,720 px;
    with the text row due too, one push of 11,840 px in one hold. A scrub's
    readout is 8,640 where it was 10,560 (SEEK-BAR.md 4.5).
  - **IRAM and static DRAM:** none.
  - **No line before the bars** (2026-11-27, SEEK-BAR.md 4.1): while a
    track's shape is read (`WaveState::coming()`, 500 ms at most) bars up
    stay as drawn and a strip drawn from nothing (a wake, the page entered)
    is its background alone; and a length the backend only estimates can't
    take bars down (`AppState::durationKnown`). Their bytes sit in padding:
    `WaveState`'s 4 before `jobMsSum_`, `AppState`'s 2 after `seekable`.
    `ui::Ui` was still 9,416 B with them, and IRAM, `.data` and `.bss` main's to
    the byte (125,915 / 25,112 / 36,392 B, both built here the same day).
- **The length of a track** for the progress: the decoders don't expose it,
  so the backend reads it when the track opens (`TrackProgress`, host-tested):
  a FLAC file's from its STREAMINFO, a VBR MP3's from the Xing/Info or VBRI
  header in its first frame (after the ID3v2 tag; a 2 KB PSRAM read). Only
  a file without one (a plain constant-bitrate MP3) falls back to the
  estimate from how fast the decoder reads the file since its first audio,
  which is exact for those. (On the device the estimate alone read 7:37 for
  a 5:20 LAME VBR track 15 s in, and 3:30 for a 3:13 FLAC.)
- **Console** `ui`: each tab's stack with scroll positions, the list's state,
  frames and fps, the governor, the UI's bus holds (count, mean, max), the
  overlays, the covers (above), **what a loop pass costs** since the last
  `ui` (`[ui] loop: N passes, mean, longest (snapshot, tab bar, page,
  status, covers at most); the longest event`; a pass or a glass event
  over 35 ms logs itself as it happens, `[ui] slow pass ... on <page>:
  a frame N us, snapshot, tab bar, status, covers` / `[ui] slow event
  tap at x,y: N us`, so a page's open or a redraw that takes too long
  shows up without a motion) and the loop task's stack never used since
  the boot ("The loop task's stack", above). `ui0`-`ui4`
  tap a tab, `uib` goes back, `uic` shows the coach cards, `uiL` lists the
  languages and `uiL<tag>` uses one (`uiL-` forgets it and the tips: the
  next boot is a fresh unit's), `uiP` shows the first boot's language
  picker, `uiT` decodes
  the covers again (their timings), `uiV` shows the volume HUD, `uiv` says how a moving list's
  frames go (the panel's scan as timed, the list's reserved memory, what a
  pushed line and a row cost now; `uiv0` / `uiv1` take the frames off the
  scan and back, to compare by eye, `uiv!` times the panel again),
  `uiw` counts the pictures put in place since the last `uiw` (how many
  went at once under a moving list, how many of the others the scan came
  on the written line of, how many something cut into; `uiw0` / `uiw1`
  puts them as they were before / whole, to compare the two),
  `uik0` / `uik1` puts a list that moves by itself, or under a finger, as
  it was before / away between two holds and above the decoder to the next
  (`uik` says which),
  `uif<ms>` sets the frame clock's period, `uiB` times the list shown (a
  row sprite's fill, a row's render, the band in place, a move), `uiBv`
  checks the sprites' fast text against M5GFX's and `uiBf0` / `uiBf1`
  turns it off and on, and
  **`uiF<c/s/p/r/l/n/f/t/g/u/w>`** shows a faked state for screenshots of what a test
  can't safely cause (display only: the radio and the card are left
  alone): the Bluetooth card connecting, searching, pairing or resting, the
  headphones lost (with the dialog), no card or one that didn't mount
  (exFAT, NTFS, GPT, can't read: on Now Playing), or a play
  waiting for the headphones (Now Playing's panel and spinner); `uiF0`
  the real state. **`uiM`**: the Albums list's mood filter (what is set,
  the albums held, the last pass's time, the carve, the editor);
  `uiMa<hex>` sets it (bare hex, as `gm<hex>`; an invalid one refused),
  `uiMa0` clears it, each pass logging its µs; `uiMe` opens the editor
  over the page shown, its taps then the scripted finger's (behind the
  library update's fence both say so and do nothing; MOOD-FILTERS.md
  9.3). **`uil<n>`**: the Library browses a synthetic
  library of n tracks (the spike's `g<n>`: 6 artists and 15 albums per 100
  tracks), to see the lists, the rail and the jump grid at the scale of
  thousands (the card has 6 artists); look only (its ids aren't the
  player's: its actions are refused, and it has no covers); `uil0` the
  card's again (`g0` or a new `g<n>` re-points it). **`uiS`**: the
  listening stats as the UI reads them (the lifetime and its counting
  days, the held condition and its edge, the phase, the snapshot served;
  then the page shown: whether the view tiles' Stats opens the hub, the hub's rows, a shelf's
  window, tray and rows, Last 7 days' look, and the counting days the
  page latched), a dark screen left dark; `uiSh`, `uiSw` and
  `uiS<shelf>[w]` open the hub, Last 7 days or a shelf over the hub, as
  their rows' taps do (shelf 0 Most played at window w: 0 the last 7
  days, 1 the last 30, 2 All time, else the snapshot's; 1 New finds, 2
  Old favourites, 3 Not played yet, 4 Recently played; with no clock
  `uiSw` shows Week shut on "Needs dates"): they wake the screen, print
  the push's ms, and are refused while the hub can't be reached (the
  stats off, the library updating, `uil<n>`'s library). `uiSx1`-`uiSx9`
  put on a made-up stats view (1 a full card, 2 nothing played, 3 no
  clock, 4 day 5 of counting, 5 folding, 6 no card, 7 waiting, 8 no
  room, 9 unread), look only: its selector a byte of the `Ui`, RAM only;
  nothing asks, and every act is refused with a toast (the tray still
  works); 1, 3 and 4 write their snapshot into the Dance tab's block
  (refused while that tab is up), and 1-9 are refused under `uil<n>`;
  `uiSx0` the card's own again, `uiSx` the list (LISTENING-STATS.md
  9.3). `uiO<p|e|l|a|d>` shows a page of the Output tab over its root, as
  a tap on its row opens it (p Pair, whose search starts as a tap's does
  and stops on the way out; e Equalizer, l Language, a About, d About's
  Device info over About), so a session has no need of a finger on a list
  of settings; `uiJ` shows Auto DJ's page over Now Playing at its root, as
  the playback menu's row opens it (`uiOj` until 0.16.0). `uiQ` prints the Library's search (open or not, over which
  index, the query, what it found, the keys live, the last work's items,
  names and time, its block, the board and, on the phone's keys, what the
  query spells; no wake); `uiQk<keys>` presses keys as taps do (a-z, `_`
  the space, `<` delete; on the phone's keys a letter presses its key, and
  2-9 too; each key's work done at once and
  logged: `[ui] search: "gla" 10 (2 artists, 3 albums, 5 songs) live
  abcz_< in 3.2 ms`), bringing the keys up first (back to them, or
  pushed); `uiQr` the results, `uiQ-` the query cleared; `uiQb<query>`
  times each prefix's last key (5 runs, each erased and typed again; no
  prefix begun once it has held the loop 2 s, counted from the command
  with the way in and a fold still to finish, the prefix under way and the
  typing back on top; on the phone's keys a letter is its key's digit) and
  types the old query back. They are refused under
  a dialog or a sheet over the keys, and each of `uiQk`, `uiQr`, `uiQ-` and
  `uiQb` first gives back a
  boost a moving list kept for its next frame (its work runs at once, in
  that pass: below the decoder, not above it).
  `uiQm<n>` sets the search keys as the Output row's tap does (saved: 0
  Letters, 1 Phone, 2 Smart, 3 QWERTY; an open search closes), `uiQm` says
  which. **`uiY`** (2026-12-08, the playlists' step 2a; the top-level
  `Y...`, the data's, is Library and queue's "Playlists"): the playlists
  as the UI holds them, nothing read from the card and no wake (the
  store, the list held, the stash, the playlist held, the name pad and
  its text; since step 2b the picker, `[ui] playlists: the picker: up
  over Queue, its item "Queue, 16 tracks" (16 of 16 tracks)` or `no
  picker up`, and whose Undo the toast offers, `[ui] playlists: the
  toast's Undo: none`, `the queue's` or `a playlist add's (0000002a)`,
  read through `offersUndo()` and `undoesPlaylist()`; the page shown,
  ": the playlist picker" among them); `uiYv` the Playlists view, as its tile
  picks it (saved); `uiY<8 hex>` a playlist's page over the Playlists
  view, as the toast's View opens it; `uiYn` the name pad for a new
  playlist; `uiYq` the playlist picker for the whole queue, as More… >
  Save as a playlist… with none ticked (2b; in 2a the name pad for it,
  a modal up closed first; refused behind the fence and with the queue
  empty; its stash, "Queue, 16 tracks", in a `noinline` frame of its
  own, `stashQueue()`, so its line never sits under the listing; a
  picker up is replaced, and one whose item went with a stash that
  failed closes). Since step 2b the picker's own forms
  (`Ui::playlistPickCommand()`, `src/ui/UiPlaylistPick.cpp`, asked before
  the rest: none of their letters is a hex digit, so `uiY<8 hex>` is
  never taken; each matched exactly, else the help): `uiYt` the playing
  track to a playlist, as Now Playing's Add to playlist… (its refusals
  first: nothing playing, a built-in track, the Library not ready,
  `uil<n>`'s library; `stashPlaying()`, a frame of its own), the picker
  over the tab shown; `uiYp` the picker's item and its rows in its order,
  `0 New playlist` first while a store is there, then `  1 0000002a
  "Kitchen" 33 tracks, seq 12` and on (or "(no list held: ...)", "(no
  playlists yet)"); `uiYp<8 hex>` that row picked, as its tap (refused
  unless the picker's list holds it); `uiYpn` its New playlist row, the
  name pad over it; `uiYx` its ✕; `uiYu` the toast's Undo as its tap,
  only when it is a playlist's (an add's in 2b; since step 2c any
  change's: "no playlist change's Undo on the toast" otherwise). `uiYp...` and `uiYx` need a picker up (`[ui]
  playlists: uiYx: no picker up (uiYq, uiYt, or + Playlist... first)`);
  `uiYt` and `uiYu` don't. A pad opening over the coach cards closes them,
  not marked seen (`ui`/`coach` not written: they share the overlays'
  panel with it, and under their picture its touches would type and Save
  unseen; shown again at the next boot; no line of their own, the pad's
  `[ui] playlists: the name pad (...)` the only one); a pad refused (the
  UI not up, the fence, no store) leaves them up, and with no memory for
  the pad the page is drawn in their place before its toast;
  `uiYk<keys>` the name pad's keys as taps press them (a-z,
  `_` the space, `<` delete: a tick, or the double buzz; since step 2c
  `!` delete's hold, the field emptied), `uiYs` its
  Save (a rename's too), `uiYc` its ‹ (with no pad up: "uiYn, or uiYpn over the picker,
  first"). `ui`'s overlays line names the pad ("name pad open (the
  picker's item)", "(a rename)", 2a's "(the queue's tracks)"), and its page line the
  picker (`, the picker for "Discovery, 14 tracks" (14 tracks stashed of
  14), 12 playlists held (1,166 B)`) or a playlist page's edit mode
  (`, editing: 3 of 24 ticked (seq 7)`, and `, the bar's 0 pressed`
  under a finger). Since step 2c a playlist page's **edit mode's
  forms** (`Ui::playlistEditCommand()`, `src/ui/UiPlaylistEditMore.cpp`,
  asked before the picker's: exactly 8 hex digits stay `uiY<8 hex>`'s,
  since an id may begin with an `e`): `uiYe` the Edit pill's tap (a row
  a sheet left held forgotten, as by the tap), or edit mode's ✕;
  `uiYe<a>[-<b>]` rows a to b (1-based, as the page numbers
  them) ticked or unticked as their taps; `uiYea` All / None; `uiYer`
  Remove; `uiYeu` / `uiYed` ▲ / ▼; `uiYem` the More sheet; `uiYemr` its
  Rename… (the pad: `uiYk`, `uiYk!`, `uiYs`, `uiYc`); `uiYemd` its
  Delete playlist… (the dialog); `uiYemd1` / `uiYemd0` the dialog's
  Delete / Cancel as their taps; anything else after `uiYe`, their
  help. Each needs a playlist's page shown (`[ui] playlists: uiYer: no
  playlist's page shown (uiY<8 hex> first)`) and, but `uiYe`, edit
  mode; a sheet, a dialog or the pad over the page is closed first, its
  owner told as by a tap outside it, but for the dialog's buttons, and
  in the dark each acts and is drawn at the wake. `uiY` says edit mode
  too (`[ui] playlists: edit mode on 0000002a: 3 of 24 ticked (seq 7)`
  or `no edit mode`), whose Undo the toast offers (`the toast's Undo: a
  playlist's last change (0000002a)`, 2b's "a playlist add's") and the
  store's record (`the last change: a remove (playlist 0000002a)` or
  `no change to undo`), and a rename's pad (`the name pad up (a rename
  of 0000002a), its text "Road trip"`).
  A stats page logs a `[ui] stats` line for each item it stages
  in place and for each act or tap it refuses, and `[ui] slow pass`'s
  snapshot part counts the stats' news pass. The screenshot (`X`) reads the list band back through the scroll
  offset, as before. For tests without a hand on the device there is a
  **scripted finger** (`Input::simulate`, replacing the panel until it
  lifts; a real touch cancels it; it does all a finger does but hold the
  format's "Hold to erase" to its end, which only a hand does:
  HOST-STATUS.md, "@format"): `uit<x>,<y>` a tap, `uih<x>,<y>` a long
  press, `uis<x0>,<y0>,<x1>,<y1>,<ms>` a swipe that lifts at once (a fling
  when fast), `uid...` the same resting 150 ms before the lift (a drag),
  `uip<x>,<ms>` a press on the button strip (y 260) for ms. A y from 240
  is the strip in all of them, through the same `StripButtons` as a
  finger: `uit160,260` clicks B, `uis160,200,160,264,80` is a swipe that
  ends there and presses nothing, and `uis160,265,160,100,120` is a swipe
  up from the strip that flings the list (`uid...` the same as a drag).
  On Now Playing a y from 218 over A or C presses that button too, as a
  finger there does (the volume keys' rows).
  The scripted finger acts as a hand does: a drag that hasn't left the
  tap's 12 px within half a second is a long press on what it landed on (a
  row's sheet comes up, and the next touch lands on the sheet: on
  2026-11-27 a 6 s drag of 160 px did that on the owner's Core2, and the
  touch after it lifted on the sheet's Play). So on a list a session
  flings (`uis`), holds a finger only where nothing acts (the Library's
  own selected segment until 2026-12-08; since the view pill, a hold on
  the root's header is a slow tap, the pill's opening the view tiles and
  the magnifier's the search, so the title of a page one level below the
  root instead: an artist's or an album's), reads `ui`'s overlays before
  each touch, and
  starts with `z`. It also reads the log after every command for a press
  on the device itself (a `[button]` line, a `[touch]` line that isn't
  `scripted`) and sends nothing more after one: the same day someone
  pressed B on the Core2 in the middle of a session (play, then pause, in
  silent mode), and three more flings went out before the session's own
  check of the queue stopped it. What a session needs of Now Playing it
  can have without moving the player's place: `uiFw` / `uiF0` (the waiting
  panel, shown only: its buttons would act) and a finger along the seek
  bar that leaves it before the lift (`uid40,150,280,96,3000`: `no seek
  (slid off the bar)`). `uiF...` and `Rf...` don't count as input: the
  screen goes dark 15 s into a run of them, and a dark screen draws
  nothing (`Ps1` between them).
  Every list motion logs `[ui] scroll: <ms>, <frames> (<fps>), draw mean/max
  (n over 35 ms), ring min, underruns +n, speaker n late of m (x ms apart
  at most), governor` when it settles (the speaker's buffers released
  later than the I2S holds, of those timed: `lib/core/SpeakerPace`), and
  under it its moves against the panel's scan: `[ui] scroll moves: N in
  their window on the panel's scan (n of them with a strip row early), N
  late, N without the scan; the address a-b lines past the band (in the
  band for n); the fling's frames N ms apart at most, n of m late; its
  frames rendered n of their rows themselves` (a scrub
  of Now Playing's seek bar the same as `[ui] scrub: ...`); a page of the
  A-Z rail's arrows logs `[ui] page: offset a to b, its rows on the glass
  in N ms, N ms after it was asked`; and a
  frame over 50 ms logs `[ui] slow frame` with its move and its renders; every touch logs
  `[touch] down/tap/long press/fling x,y (raw x,y)` (with `scripted` for
  the scripted finger's), every move of the queue's current entry
  `[queue] now at n of N (state)`, every tab change (`[ui] tab: Queue`) and
  every action that plays something (`[ui] queue: play entry n (its row's
  bar)`, `[ui] now playing: next`, `[ui] library: play 14 tracks`, `[ui]
  shuffle all: 77 tracks (shuffle on; was off)`), every queue edit from the Queue (`[ui] queue:
  removed 2`, `... to play next`, `... clear up next`, `... cleared`) and
  every output change (`[output] ...`, `[ui] bluetooth: ...`). `ui` adds
  the Bluetooth link and session and the queue's marks.
- **The queue jump seen once (entry 24 to 2, during a screenshot)**: every
  path that sets the current entry was reviewed. The player moves it only on
  `play(n)` (the console's `i<n>`, the Queue's row-bar Play), prev/next and a
  track's end or failure (always ±1, logged by the audio on a failure),
  `playNow()` (a Library Play: the queue replaced, a toast), a removal of
  the current entry (a toast), undo (logged) and the queue's restore/remap
  (boot, `g0`). A jump to entry 2 with the queue's size unchanged is only
  `play(1)`: the console (it prints `> play 1`; nothing was sent) or **the
  Queue's row-bar Play, which had no toast and no log line**. The same log
  shows the Dance tab opening at 341.7 s, 2.5 s after the jump, with no
  console `d`: only a tap on the Dance tab does that, so fingers were on the
  glass then; and the Queue opened at its remembered top (it had been left
  at "@0px"), where entry 2 is the second row. So the likely cause is three
  touches (the Queue tab, row 2, its Play) that nothing logged at the time.
  Now touches, tab changes and that Play are all logged: a repeat will say.

The UI costs ~200 B of static internal RAM (the font slots' pointer, the
drawing helpers' state, the host adapter; the pages' text buffers, the
Pair screen's device list copy and About's and Device info's facts are
members, in PSRAM with the Ui); the Queue and Output screens added ~160 B more (the
Bluetooth session and the link's published state, the pairing's name; the
scan list and the learned track lengths are in PSRAM). The boot log's
`[ui] internal RAM ... before the UI, ... after` line has the rest. The covers add ~340 KB of PSRAM (the
LRU and the worker's buffers) and, only while the worker lives, its 7.5 KB
stack.

## UI spike (browsing UI groundwork)

The browsing UI follows the tab bar design. Its riskiest parts are measured
first by tools that stay in the firmware as diagnostics
([UI-SPIKE.md](UI-SPIKE.md)): an input lab (button and glass-touch timing,
target practice near the bottom edge, haptic ticks), a scroll lab (a
virtualised list flick-scrolled while audio streams from the SD card, with
per-slice SPI bus hold times and the ring fill), a font probe and a thumbnail
probe. The pieces the real UI will keep are portable and host-tested:
`LibraryIndex` (the library as a PSRAM string arena, fixed records and
sorted views, built from the card's folders: now the single store, see above),
`TextFold`, `TouchGesture`, `KineticScroll`
and `ScrollGovernor` (lists back off the SPI bus when the decoder's buffer,
`Core2AudioBackend::bufferedMsNow()`, runs low), and round 2's `VScrollMap`
(the LCD's hardware vertical scroll, `ui/ListScroller` on the Core2: the
user found it "much smoother") and `RefillPacer`. On the Core2, `LcdLock`
times each LCD hold of the bus it shares with the SD card. Round 2's
interaction boost (the decoder lowered below the loop while a list moves)
measured worse and was removed. The scroll lab now runs the
recommended setup by default: the hardware scroll, a 30 fps cap kept on
the frames' deadlines, flings capped at 2,000 px/s, and the A-Z rail hidden
while the list moves (it sits in the scrolled band, and jittered).

## Power measurement

Nothing had been measured on battery (every POC run was on USB), so every
battery-life estimate was a guess. The console's `P` commands (with Enter;
`src/app/PowerLab`, `src/app/PowerProbe`, `lib/core/PowerWindow`) measure
what the Core2 draws and switch one consumer at a time. All of it is off
until a `P` command: then the loop reads the power chip 10 times a second.

**What is read.** The AXP192 through M5Unified's I2C, from the loop task:
reg 0x00 (which supply is there), 0x56-0x5F (ACIN and VBUS voltage, 1.7 mV;
ACIN current, 0.625 mA; VBUS current, 0.375 mA; the chip's temperature,
0.1 C), 0x78-0x7F (battery voltage, 1.1 mV; charge and discharge current,
0.5 mA, 13 bits; APS, the system rail, 1.4 mV). Three I2C transactions,
~0.7 ms per sample. M5Unified already switches every ADC on (reg 0x82 =
0xFF, 0x83 = 0x80) at 25 Hz; the probe checks and says so. Samples go into
5 s windows: mean, min and max. At 160 and 80 MHz the chip's ACIN current
now and then reads 0-15 mA for a single sample on USB: such a sample is
held until the next, and left out (counted as `glitches=N` on the line)
when that one is back up; a drop that lasts counts (`power::Window`,
host-tested). A window a console command starts is timed from that
command's `millis()`, a moment after the loop's: it isn't taken as 2^32 ms
old (`Pl`'s first line said "4294967.5 s: no samples").

`P` prints one line at the end of a 5 s window; `Pl` prints one every 5 s;
`Pw` appends every window to `/.player/power.csv` on the card; `Pm<name>`
marks a change (the window ends there, so the next is all after it). The
line's format (one line on the console; `x` stands for the numbers):

```
[power] 5.0 s n=50 in=x mA (min..max) x W (min..max) [<supplies>: ACIN x V x mA, VBUS x V x mA]
  bat=±x mA (min..max) ±x W x V aps=x V x C [cc=...] | bl=127 (DC3 2875 mV) screen=on cpu=240 MHz
  play=playing out=bt link=<phase> stream=started amp=off exten=off led=0 imu=suspended taps=off dance=hidden bg=<search> radio=N% loop=auto tx=-12..+3 dBm (Normal)
```

`<supplies>` is what reg 0x00 says is present (ACIN, VBUS, both, none);
`cc` appears while the coulomb counter runs; `tx=` is the Bluetooth power
setting's range, or `Pt`'s levels once it set them (`tx=+0..+3 dBm (Pt)`),
until the Bluetooth power row is next tapped (it replaces them).

- **in** is what comes in from USB. Which AXP192 pin USB-C reaches on this
  board isn't assumed: ACIN and VBUS are both read and added (the one
  without a supply reads ~0 mA; with the 5 V boost on, VBUS can show the
  bus's own ~5 V with no current).
- **bat** is + charging, − discharging. With USB in, the Core2 runs from
  USB, so the battery current is the charger's, not the device's.
- **Two ways to measure.** (1) On USB with the battery full (bat ~0: the
  charger has stopped; it restarts once the cell sags, which spoils long
  runs): `in` is the device's draw. (2) On battery alone, the real case:
  serial goes with the cable, so start `Pw` (and `Pq1`) first, unplug,
  and read the CSV off the card afterwards. `Pq1` starts the AXP192's
  coulomb counter (the battery's charge and discharge, integrated in the
  chip: best for overnight runs); P lines then show the net mAh and the
  average mA since.
- Average at least 60 s per condition and alternate A/B/A: the 25 Hz ADC
  against Bluetooth's TX bursts is noisy. The probe's own reads cost
  ~0.1 mA of CPU while it runs.

**At boot** (app/BoardPower, docs/ENERGY.md item 9) the BMI270 is
suspended and the 5 V boost is off (`cfg.output_power = false`); the green
LED is off (M5Unified's default). One line says so: `[power] boot: IMU
suspended, 5 V boost (EXTEN) off, green LED off`. A second one reads the
touch controller's power registers: `[power] touch: ctrl=1 monitor_after=30s
period_active=10 period_monitor=40 mode=Active (to Monitor by itself after
30 s untouched)` on this Core2. The chip drops to Monitor, its slow scan,
by itself, so the firmware doesn't set it (docs/ENERGY.md section 5, Audit
2: measured).

**The knobs** (each says what it was and what it is now, and is undone by
its opposite; only `Pcb` and `Pst` are saved):

| Command | What it switches | Notes |
|---|---|---|
| `Pb<0-255>` | backlight while the screen is bright (M5GFX: AXP192 DCDC3, 2.5-3.275 V) | the screen policy's Bright level until restart, `Pb0` the setting's (Medium, 100; M5GFX's own default was 127, 2.875 V); refused while dim, off or on the glance (one set before shows on it); it still dims and goes off (Screen off after: Never holds it) |
| `Ps` / `Ps0` / `Ps1` / `Psk` | the screen policy: its state / Off now / on / the PWR key's short press, as if pressed | Off is the policy's (backlight off, ILI9342C sleep-in, the UI draws nothing); a touch then does what Touch when off says (by default nothing, `[screen] no wake by touch at x,y (raw): touch when off: Nothing ...`; Wake: it wakes it and does nothing else, `[screen] wake by touch at x,y (raw)`; Track: the glance), and after a wake by a touch or the PWR key, with no input after it, it goes off again in 10 s (the pocket guard); `Ps1` on the glance opens the whole screen; `Ps` names the choice (`touch when off: Nothing`) and the glance; off (or the glance) with nothing playing, the Bluetooth search rests after its burst (`setQuiet`) |
| `Psf` | a real finger landing at 160,120, as the wake latch reports it | on a screen where a touch doesn't act (off, dim, the glance, an event's wake), what Touch when off and the level make of it, logged as a real one's (`[screen] the glance by touch at 160,120 (raw): off again in 10 s ...`); on a lit screen it says a touch acts there (`uit` taps it). The scripted finger (`uit`, `uis`, `uip`) bypasses the latch, so it can't show the choice: from Off or the glance it opens the whole screen (its strip presses still act, as from Off) |
| `Pst0` / `Pst1` / `Pst2` | Touch when off: Nothing / Wake / Track (saved) | as the Output row: `[screen] touch when off: Nothing -> Track (saved once the taps rest)`; from the next touch on an off screen (during a glance, from the next touch on it) |
| `Pc<mhz>` | CPU clock now | only 160 ↔ 80 (same 320 MHz PLL); 240 ↔ 160/80 retunes the BBPLL the Bluetooth radio runs from, refused. 80 not while audio runs, and back to 160 by itself when it starts |
| `Pcb<mhz>` | CPU clock from boot (saved) | 160 or 240 (`Pcb0` the default, 240), set before Bluetooth starts; the Output tab's CPU speed is the same NVS value |
| `Pt<min>,<max>` | Bluetooth BR/EDR TX power levels 0-7 (−12..+9 dBm) | a test until restart, not saved (the Output tab's Bluetooth power is the setting, default 0,5: −12..+3 dBm; a change there wins); `Pt` alone reports the setting too; from the next page, scan or connection (with a link up the line says "applies from the next connection": the link keeps its level; `Pt` alone reads back the controller's setting, the new range at once, not the link's level) |
| `Pe0` / `Pe1` | the 5 V boost (EXTEN, M-Bus/Grove 5 V) | M5Unified's setExtOutput(); off from boot (`cfg.output_power = false`) |
| `Pg0` / `Pg1` | the green LED | off at boot |
| `Pi0` / `Pi1` | the BMI270 IMU suspended / on | suspended from boot (app/BoardPower); nothing reads it |
| `Pf` / `Pf0` / `Pf1` | the FT6336U touch controller: its power registers / Active / Monitor now | Monitor is its slow scan (a touch takes it back to Active); 3, Hibernate, is refused (only a reset brings it out, and its reset line is the LCD's); with `ctrl=1` the chip returns to Monitor by itself 30 s after the last touch, so an Active A/B repeats `Pf0`; the P line's `touch=` is the mode last read or written |
| `Pa0` / `Pa1` | the speaker amp (NS4168 enable, AXP192 GPIO2) and M5.Speaker's I2S | by itself it goes off 2 s after the speaker goes quiet; `Pa0` off as soon as it is quiet (no 2 s wait); `Pa1` on (zeros, silent) and held on, through playing and pausing, until `Pa0` (`amp=held`) |
| `Pd<ms>` | the loop's idle delay while nothing animates (1-100) | `Pd0` the UI's own (~5 ms); never while a list moves or the Dance tab is up |
| `Pk0` / `Pk1` | the dance beat tracker (and so the outputs' taps) | the taps are on only while the Dance tab is up and the tracker is on |
| `Pr0` / `Pr1` | the background Bluetooth search: rest now / a burst again | stays connectable; `link=resting`, `bg=resting`; a connect, the Pair screen or a play waiting for the headphones starts a burst |
| `Pz` | plays `tone:silence` next | an hour of zeros: the output runs at its full rate (SBC over Bluetooth), nothing is heard; a full queue (its cap of 5,000, docs/QUEUE-MODES.md section 15) pushes out its oldest played entry to take it (15.8), and one with no played entry to push out refuses it, so it plays as the queue then; either way `qu` puts the listener's back |

`tone:silence` is a built-in track (TrackCatalog) that isn't queued with
the others: only `Pz` plays it. Nor are the rate converter's test tracks
(`TrackCatalog::rateTests()`): only the console's `Rt` plays them, on
their own (the player stopped first, so nothing follows them).

## Build notes

- **pioarduino** (Arduino-ESP32 3.3.12 / ESP-IDF 5.5.5) instead of the official
  platform, which is stuck on Arduino 2.0.17. On Windows, build from PowerShell
  with `MSYSTEM` unset.
- **IRAM is the scarcest resource** on the original ESP32 (128 KB). Bluetooth
  plus M5Unified overflowed it with the prebuilt Arduino libraries. Two fixes:
  `lib_archive = yes` (pioarduino otherwise links every library object), and
  `tools/iram_diet.py`, which moves the libc functions that the rev-1 PSRAM
  workaround pins in IRAM back to flash (this rev-3 chip doesn't need it).
  It fails the build when it moves nothing (a toolchain or framework update
  changed the objects: its docstring says what to do) and warns about any
  name that no longer matches; a build logs `iram_diet: 51 of 51 libc
  objects moved to flash`. About 5 KB of IRAM is left (5,176 B from the
  seek bar on; 5,161 B on 2026-11-06, with the mood filters' data path
  and editor or without; neither they nor the MP3 pin below take any).
  WiFi fits in it. The ESP-NOW link spike (2026-10-19) measured the
  WiFi driver and ESP-NOW, without lwIP, at 2,676 B: 5,161 B free
  before, 2,485 B after. It costs so little because Arduino's prebuilt
  libraries keep WiFi's optional IRAM code in flash
  ([SWAP-MODE.md](SWAP-MODE.md) section 5.2; section 6 ranks what to
  free next).
- **malloc's internal limit is 4,095 B, not the core's 4,096**
  (2026-11-19; main.cpp's `kMallocInternalMax`, set first thing in
  `setup()`, logged after `[heap] boot` as `[heap] malloc: up to 4095 B
  internal RAM first, larger PSRAM first`). The Arduino core sets
  `CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL` (4,096) before `setup()`; malloc,
  `new`, calloc and realloc try internal RAM first up to the limit and
  PSRAM first above it, each falling back to the other (heap_caps.c
  `heap_caps_malloc_default()`). It is set only where the core set its own
  (`CONFIG_SPIRAM_USE_MALLOC` without `CONFIG_ARDUINO_ISR_IRAM`, which
  keeps malloc internal so IRAM interrupts may call it) and with PSRAM in
  the heap (`heap_caps_get_total_size(MALLOC_CAP_SPIRAM)`: `psramFound()`
  is only the chip found, and adding it to the heap can still fail); a
  `static_assert` stops the build if the framework's limit isn't 4,096, as
  the allocations between the two were never audited. One less moves every
  allocation of exactly 4,096 B: the stdio buffer of every File (the
  card's: FatFs's `st_blksize` is 0, so Arduino's VFS calls
  `setvbuf(4096)`; the flash library's: newlib sizes it by LittleFS's
  `st_blksize`, 4,096): the playing file's, the queue's save's,
  library.idx's and the Opus cache's; and the response list of each
  Bluedroid SDP search (`SDP_MAX_LIST_BYTE_COUNT`: the link's, AVRCP's
  3.5 s after it, a pairing's). By code both can be live at the boot's
  lowest internal RAM ([OPUS.md](OPUS.md) 2.1, "G5 since the card
  worker"). MEASURED there: the dip's size at AVRCP's set-up (about
  5.5 KB on main, about 3 KB with the limit: rd-g5-fix2, 2026-11-19) and
  the MP3 play's (about 9 KB); and with the headphones in their case the
  boot's lowest internal RAM rose 4.4 KB with the limit (`gs`: 59,408 B
  since the boot on main, 63,768 B on the branch at a9c4636; 59,924 B and
  64,264 B while a step ran; rd-bench-main2 and rd-bench-fix, 2026-11-19),
  which fits the play file's one 4,112 B block. Code reading, unconfirmed
  until the owed reading below: that the SDP list is still allocated at
  the dip's bottom (it is freed with the SDP channel, perhaps before AVCTP
  opens). `RingOutput`'s assert (under 4,096 B) keeps it internal.

  **Its cost on the decode path.** Each refill (newlib's `__srefill`, a
  4,096 B `f_read`) now fills the PSRAM buffer, the SD driver copying the
  SPI FIFO by CPU (lib/SD `sd_diskio.cpp`: by code 128 cache lines written
  at about 525 cycles each, RESAMPLER.md 10d, about 0.28 ms at 240 MHz,
  under FatFs's volume lock and holding the SPI bus), and the decoder then
  reads it out of PSRAM. MEASURED on the device (2026-11-19, the
  headphones in their case, after the boot's walk, 240 MHz; `b` on main
  89188f4's firmware, run rd-bench-main2, against the branch at a9c4636,
  rd-bench-fix; two benches each), on two bench-only noise files outside
  `/music`, never played: `/bench/ram/n320.mp3` (40 s of pink noise, MP3
  320k CBR, 44.1 kHz) and `/bench/ram/n2496.flac` (30 s of white noise,
  FLAC 24/96, 2.1 Mb/s):

  | Bench | main (rd-bench-main2) | the limit (rd-bench-fix) |
  |---|---|---|
  | n320.mp3, 20.1 s decoded | 4.98 / 5.03 s (24.8 / 25.1 % of a core) | 5.13 / 5.10 s (25.6 / 25.4 %) |
  | n2496.flac, decode only, 20.0 s | 7.47 / 7.35 s (37.3 / 36.7 %) | 8.24 / 7.97 s (41.2 / 39.8 %) |
  | n2496.flac, decode + convert to 44.1 kHz | 14.22 / 14.22 s (71.1 / 71.0 %) | 14.77 / 14.77 s (73.8 / 73.8 %) |
  | an MP3 of silence on the card, 20.1 s decoded (the control) | 1.86 s (9.3 %) | 1.85 s (9.2 %) |

  The difference over the refills (the bytes read over 4,096): about
  0.56 ms a refill on the MP3 (+0.11 s over 196), 0.54 ms on the FLAC
  decoding (+0.69 s over 1,297), 0.42 ms with the converter (+0.55 s over
  1,297): about 0.55 ms each, inside the 0.3-0.7 ms estimated before the
  bench. In a core's share: +0.5 points on the MP3 320k, +3.5 decoding the
  24/96 FLAC, +2.8 with the converter; a 16/44.1 FLAC (about 0.9 Mb/s,
  about 550 refills in 20 s) about +1.5 points (PROJECTED from the
  per-refill cost). 88.2 and 96 kHz don't play in the shipped build
  (`MSTREAM_HIRES_RATES` 0): the 24/96 cost matters once hi-res is on. Of
  the 0.42-0.56 ms a refill, the fill is what holds the volume lock and the
  bus (by code about 0.3 ms, above; the rest is the decoder reading the
  buffer out of PSRAM, outside both): the decoder's hold of them grows by
  at most about 0.5 ms at each refill, about 0.3 ms of it by code
  (DecodePass's 40 ms and G6 unchanged). The buffer lands
  wherever the heap puts it, each open anew: the decode task runs on core
  1, and from 0x3FA00000 up PSRAM shares core 1's cache with the decoder's
  code (RESAMPLER.md 10d, `ui/HotMem.h`: why libmad's state is pinned
  below it); where these benches' buffers landed wasn't recorded. If that
  cost is too much (the owner's call), one 4 KB block pinned in the lower
  2 MB for the play file (the option the limit was chosen over: a
  play-file source on `cardfat::FatFile`) fixes the placement, the limit
  kept for the rest.

  **The audit** (2026-11-19, of what the image links: the project's
  objects and every archive member the linker map names, disassembled with
  their relocations, each constant followed into the allocator calls; the
  sizes that vary, read by hand):

  | Allocation of 4,096 B | In this image | In PSRAM |
  |---|---|---|
  | A File's stdio buffer: Arduino FS `VFSFileImpl`'s `setvbuf(f, NULL, _IOFBF, 4096)` on the card (vfs_api.cpp, a read and a write open: FatFs's `st_blksize` is 0); newlib's own on the flash library, sized by LittleFS's `st_blksize` (4,096; esp_littlefs `vfs_littlefs_fstat()`) | every File: the card's and the flash's | fine: tasks copy in and out; FatFs moves sectors over the SPI FIFO, as the walk's PSRAM FILs and the sector cache do already; a LittleFS whole-block read into it passes through `esp_flash_read()`'s temporary internal bounce buffer (it works, and the flash library isn't on G5's path) |
  | Bluedroid's SDP response list (sdp_discovery.c `process_service_attr_rsp`, `process_service_search_attr_rsp`) | every SDP search | fine: parsed on the BTU task; Bluedroid's 4,112 B buffers are in PSRAM already |
  | Bluedroid `bta_gattc_discover_pri_service`, `bta_hf_client_at_parse` | linked, never run (no GATT client, no HFP) | fine: task data |
  | Arduino SD `sdcard_mount`'s `f_mkfs` work buffer (`FF_MAX_SS`) | only with `format_if_empty`, which LocalStorage never passes | fine: the SPI FIFO |
  | The Bluetooth controller's OSI `_malloc` (IDF bt.c: plain `malloc`, called from libbtdm_app) | yes: `btdm_task_post()`'s copy of a posted message's parameter, its only caller (small control messages: the controller's init, enable and disable, Tx power, coexistence; HCI packets don't go this way) | fine: task context; the controller's DMA and interrupt memory comes from `_malloc_internal` (internal, DMA-capable by its caps) or its reserved exchange memory |
  | FreeRTOS's timer task stack (`vApplicationGetTimerTaskMemory`) | yes | not moved: `pvPortMalloc()` asks for `MALLOC_CAP_INTERNAL`, as every task stack does |
  | OTA's sector buffer (Arduino `Updater.cpp`, `EspClass::getSketchMD5()`; esp_ota_ops, esp_https_ota) | not linked (this firmware has no OTA) | would work: `esp_flash_write()` copies a buffer outside DRAM through a 32 B stack buffer, `esp_flash_read()` reads into one through an internal bounce buffer |
  | WiFi, LWIP, wear levelling (`CONFIG_WL_SECTOR_SIZE` 4096) | not linked | - |
  | `xRingbufferCreate()` storage (plain malloc) | `i2cSlaveInit()`, Bluedroid's SPP: linked, never called; the UART driver asks by caps (`xRingbufferCreateWithCaps`) | - |
  | sizes that can come to 4,096: a FILE's own buffer (`st_blksize`), libFLAC's rice and residual arrays (partition order 10, a 1,024-sample block), Print, String and log buffers, vectors, Bluedroid's packets | yes | fine: task data (libFLAC's usual arrays, 16 KB at 4,096-sample blocks, are in PSRAM already) |

  Nothing that needs internal RAM gets it from malloc's limit: a task
  stack, a DMA buffer (the I2S driver's, `CONFIG_I2S_ISR_IRAM_SAFE`, by
  its caps; the SPI master driver bounces one) and what an IRAM interrupt
  touches are all asked for by caps. The linked M5GFX (0.2.30) has no
  guard of its own: its SPI DMA sends whatever it is given (Bus_SPI.inl
  `writeBytes()`). Today's calls are safe: a sprite asks for DMA only
  through `SpriteBuffer::use_dma()`, which checks `heap_capable_dma()`
  (SpriteBuffer.inl, LGFX_Sprite.hpp), `pushImage()` defaults to no DMA (a
  write under 1 KB is copied into its DMA-capable flip buffer and sent
  from there), and nothing in src/ calls `pushImageDMA()`. A future
  `pushImageDMA()` or `writeImage(..., true)` from a plain-malloc buffer
  of exactly 4,096 B would now send DMA from PSRAM, which the ESP32 can't:
  such a buffer must come from `heap_caps_malloc(..., MALLOC_CAP_DMA)`.
  ESP-IDF allows the limit anywhere from 0 to 131,072 (its own default
  16,384), so its code can't count on it. Owed on the device: the play
  file's internal RAM around its open (about 4.1 KB before, about 0
  after), the bench on a real 16/44.1 FLAC and an Opus file before and
  after, each with the play FILE's buffer address beside it
  (`fp->_bf._base`, against 0x3FA00000), and a pairing from the Pair
  screen. The console's bench is `b/path` (the rest of the line, spaces
  kept; OPUS.md's `b</path>` is notation).
- **The MP3 synth loop is pinned at the front of flash.** The same
  `tools/iram_diet.py` puts libmad's synthesis (`dct32`, `synth_full`,
  `mad_synth_frame_onens`), AudioGeneratorMP3's per-sample `GetOneSample`
  and `loop`, and the outputs' per-sample calls first in `.flash.text`,
  each with its literal pool, and libmad's window `D` and the two outputs'
  vtables first in `.flash.rodata`. Both sections start at the same
  address in every build and each block is under 16 KB, so those lines
  keep their sets of the 2-way flash cache whatever else changes, at most
  two in a set. Left to the linker, the seek bar's build put three of
  them in 13 sets and One More Time decoded at 3.8x realtime instead of
  4.8x ([RESAMPLER.md](RESAMPLER.md) section 10e). It costs no RAM and no
  flash. **`tools/cache_guard.py`** (a post-script) reads `firmware.elf`
  after every link and fails the build when a set holds three of the
  loop's lines on the bench's or playback's path, the pin is missing, or
  a hot item is out of it; it prints which sets, what shares them and
  where each item is. A build logs `cache_guard: ok: the MP3 synth loop's
  hot lines, at most 2 in a set (bench), 2 in a set (playback); pinned:
  ...`, then any warning (a hot function it reads only in part: a
  switch's jump table, a landing pad). The hot set is one table there
  (`HOT`, `PATHS`) for the pin and the check; `firmware.elf` depends on
  the build's sections.ld, so a change to it relinks. It runs on any ELF
  too (`python tools/cache_guard.py firmware.elf`); its tests: `python
  -m unittest discover -s tools -p "test_cache_guard.py"`.
- **`tools/no_psram_fix.py`** (a pre-script) compiles everything
  PlatformIO builds (src/, lib/core, the libraries, the Arduino core)
  without that workaround's `-mfix-esp32-psram-cache-issue`, a `memw`
  after every 8- and 16-bit store; the link keeps it, so the prebuilt
  libs and the IRAM layout don't move. It needs a rev-3 chip, so
  `setup()` halts first on an older one (docs/ENERGY.md section 5, P3a).
- **`tools/shadow_guard.py`** (a pre-script, in core2 and the envs that
  extend it, and in native) compiles our own code, src/, lib/core and
  test/, with `-Werror=shadow=local`: a local, a parameter or a lambda's
  parameter that hides a local or a parameter of an enclosing scope
  fails the build (both of GCC's classes: `local` and
  `compatible-local`). The framework, `.pio/libdeps` and lib/SD (the
  Arduino core's SD library, copied) keep their flags; their headers
  don't escape it where our files include them (with `-I`, not
  `-isystem`: an inline function or a template in M5GFX's, M5Unified's
  or the IDF's is compiled with the flag). None trips it today; one an
  upgrade brings goes between `#pragma GCC diagnostic push`, `ignored
  "-Wshadow=local"` and `ignored "-Wshadow=compatible-local"` (both:
  ignoring `-Wshadow` leaves them on) and `pop` around its include.
  0.14.0's empty Now Playing redrew itself on every lit pass because of
  such a slip ([UI](#ui), Now Playing with nothing queued). It is a
  build middleware, as no_psram_fix's, that adds the flag in place to
  each environment collecting one of those files (the project's,
  lib/core's): `build_src_flags` reaches src/ and test/ only, and a
  `library.json` for lib/core would change the builder PlatformIO picks
  for it. Being an environment's, the flag reaches what else that
  environment compiles: in native, PlatformIO's generated
  `unity_config.c`, and FatFs (test/support/fatfs, in each suite's
  `fatfs_unit.c`), which `FatFsBuild.c` takes out with those pragmas. On
  every build (and before an upload) it prints what it reached, as
  core2's `shadow_guard: -Werror=shadow=local on 219 of our files (src/
  70, lib/core 149)` with main 4454316 merged in (each new file of src/
  or lib/core adds one), and reaching nothing fails the build; lib/core
  is the `core` folder of the project's `lib_dir`. When it came in
  (2026-11-19) it found 8: the noCard, five in the firmware
  (Core2AudioBackend's FLAC metadata walk, the sleep line's x, CardTags'
  section stride, LibraryBuilder's seen record, TagStore's sort
  comparator) and two in the tests (test_hold_button, test_ogg_opus);
  merging main 4454316 (#61, the listening stats' S1) in brought two
  more, in test_autodj_join's model of the stats' boot scan (a `file`
  and a loop's `n`); each inner one renamed (no change in behaviour).
  The full `-Wshadow` stays off: on src/ and lib/core it gave 28
  warnings then, 17 a parameter or local named as a member (a
  constructor's `alloc` and `release`, say), 5 as a global and the 6 of
  this class (test/ not counted), the first 22 not read one by one.
- **Flash: QIO at 80 MHz** from 0.6.0 (`[env:core2]`; docs/ENERGY.md
  section 5, P2; measured: list scrolling with an MP3 +65 % at 240, MP3
  decode -9 %). The QIO bootloader (`bootloader_qio_80m.elf`) switches
  the flash to quad itself; its header, like the app's, says DIO, which
  the ROM reads it with, and the app links the `qio_qspi` libs.
  **`[env:core2-dio]`** is the same firmware in DIO at 40 MHz, as M5
  ships the Core2 and as v0.5.0 was released: CI builds it beside core2
  and every release carries it as `…-dio-full.bin`, for a Core2 whose
  flash can't take QIO (it keeps restarting; the ROM's download mode
  still takes a USB flash). The web installer writes the QIO image.
  `flash_guard` checks the bootloader against the env (its header's
  frequency; the QIO code only in a QIO build) and records the mode in
  `firmware.parts.json`; `tools/package_release.py` refuses a core2 that
  isn't QIO, a core2-dio that isn't DIO, or two builds of different
  sources. DIO at 80 MHz (the old `[env:core2-dio80]`, dropped) benched
  the same as at 40: the app runs the flash at 80 MHz after the PSRAM
  init either way. `[env:core2-psramfix]` builds the image with the PSRAM
  workaround kept (P3a's "before"), QIO like core2.
- **`tools/flash_guard.py`** checks the flash layout after every build: the
  app's room in its slot, the merged `firmware.factory.bin`, NVS above it
  ([Flash layout](#flash-layout)).
- **`tools/version.py`** (a pre-script) names the build from git, and with
  `RELEASE=1` refuses anything but a clean tagged tree
  ([Versions](#versions)).
- **CI** (`.github/workflows/firmware.yml`, GitHub Actions on
  ubuntu-24.04): every push, pull request and `v*` tag runs the host
  tests, the core2 and core2-dio builds (`RELEASE=1` on a tag) and
  `tools/package_release.py`, and keeps `dist/` as the run's artifact. A
  tag then makes the GitHub Release and, when it is the newest full
  release (the highest `vX.Y.Z` tag; not a `-rc.1`), marks it Latest and
  deploys the install page to Pages: an older tag's run, from two tags
  pushed together, a fix on an old line or a re-run, never takes either
  back. The `pages` concurrency group only orders deployments; this
  decides which one may happen. A re-run publishes a release an
  interrupted run left as a draft (`gh release create` makes a draft,
  uploads, then publishes) and leaves a published one alone. The YAML is
  plumbing only: what to package and how to check it is in the script,
  which runs the same locally. Pinned: PlatformIO Core 6.2.0 (pioarduino
  needs at least that; it is what the local builds use), Python 3.12, each
  action by commit, ESP Web Tools 10.4.0 by version and the entry script's
  SRI hash.
  Caches: `~/.platformio` (the toolchain, ~1 GB; PlatformIO reinstalls
  what `platformio.ini` pins whatever was restored) and `.pio/libdeps`
  (only for the exact `platformio.ini`).
- **Packaging** reads only the build's outputs: the version from
  `generated/PlayerVersion.h`, and the pieces from `firmware.parts.json`,
  which `flash_guard` writes once it has checked each piece (bootloader,
  table, boot_app0 from the framework, app) is byte for byte the merged
  image at its offset, with the env's flash mode. It refuses a build whose
  `firmware.bin` app description doesn't hold that version and
  `firmware.elf`'s SHA-256 (a stale build directory). It packages two
  builds: core2 (QIO: every file but one) and core2-dio, whose merged
  image is the release's `…-dio-full.bin` (with its own `…-dio-elf.zip`:
  the ELFs differ). The DIO build gets the same checks against its own
  pieces, and must be the same source as core2 (version, tag, commit,
  release flag, its `lib_deps` checkouts at the same pins); core2 must be
  QIO and core2-dio DIO (`firmware.parts.json`'s mode and the QIO code in
  the bootloader), so swapped or stale builds are refused. It also packs the source tarball: the
  repository's files (`git ls-files`), each git-pinned `lib_deps` checkout
  (its `.git/HEAD` must be the `platformio.ini` pin) and, found through the
  build's `.d` files, the Arduino core's `cores/esp32`, the board variant
  and each framework library compiled, whole: the GPL (ESP8266Audio) and
  LGPL (the core) source a binary must stay available with, from the same
  place. The zips and the tarball carry the commit's time, so packaging
  a build twice gives the same bytes and the same `SHA256SUMS`. The page
  and the notes are templates (`site/index.html`,
  `.github/release-notes.md`) with `{{NAME}}` placeholders; an unknown one
  fails the packaging.
- **The install page** is ESP Web Tools with one part, the merged QIO
  image at 0x0 (the page and the release notes name the
  `…-dio-full.bin` for a Core2 that keeps restarting): safe for updates because NVS sits above anything it writes ([Flash
  layout](#flash-layout)). `new_install_prompt_erase` makes the dialog ask
  whether to erase (yes for a first install over other firmware, no to
  update), and `new_install_improv_wait_time: 0` skips its Improv probe
  (no WiFi to provision), so no Improv packets reach the serial console.
  The firmware is served from Pages next to the manifest: the installer
  fetches it from the page's origin, and GitHub release files have no
  CORS headers.

## Roadmap

1. **Sync over WiFi.** The transfer ships per-file tag records, the card
   contract of docs/METADATA.md part 2 (`/.mstream`: a root, a tags file,
   thumbnails), not index files built by mStream; the player builds its
   own index from them and its own scan (METADATA.md part 3, built through
   N10). The transfer software comes first (mstream-terminal, on a PC);
   the device as the sync agent later, following the same protocol
   (METADATA.md 2.12.4). WiFi and Bluetooth don't share the radio well, so
   sync is its own mode.
2. **UI follow-ups**: covers and lengths come with the records (the
   transfer's thumbnails, read since N10; the records' lengths are the
   index's); the Output tab's Library row and Rescan tags (METADATA.md
   3.3.6); a double buzz for inert buttons.
3. **AutoDJ:** the transfer writes the AutoDJ index (MPDJ v2,
   [AUTODJ-INDEX.md](AUTODJ-INDEX.md), the format decided 2026-10-13): per
   track a 512-byte slot of 169 neighbours from mStream's embeddings (the
   exact 84 nearest, then a spread sample down to level 140, cosine
   0.547). **The player's Auto DJ is built** (2026-10-14, for 0.11.0:
   [AUTODJ.md](AUTODJ.md)): it reads the anchors' slots ahead, one a
   loop pass, so a pick usually reads none (at most 2), gates on the best
   listed score to the last 5
   tracks that played or to the seed, with its cooldowns and its BPM/key
   preferences, and adds a track as the queue's last one starts. Three
   device checks ran (2026-10-13 to 16, AUTODJ.md section 14). Left: the
   two-hop through the head in "stay on seed" (M7, only if the breaks it
   would cut are heard), and mStream's exact DJ, a later addition to the
   file (cell-ordered codes, AUTODJ-INDEX.md Appendix A, provisional).
4. **Server discovery without mDNS** (it doesn't work in Docker installs), then
   the device-code pairing flow.
5. The rate converter's Bluetooth switch check and the 88.2/96 kHz gate
   (its block path and MAC16 kernel are done: 5.9 % of a core at 240 MHz
   for 48 kHz; at 160 MHz a 48 kHz MP3's start still refills twice as
   long as a 44.1 kHz one's, a refill-pacing question:
   [RESAMPLER.md](RESAMPLER.md) section 10), the RCA/3.5 mm module
   (`cfg.external_speaker.module_rca`), SD card verification, power management.
6. **Listening stats** ([LISTENING-STATS.md](LISTENING-STATS.md)): its S1,
   the store, is built and host-tested (the plays counted from the play log
   into `/.player/stats.bin`, the console's `H`; Storage above), reworked
   since its device rounds 1 and 2 (2026-11-12 UTC) to a fixed resident set
   (the plan's 5.14, R1-R7, 2026-11-16), moved to internal RAM after its
   device re-run (2026-11-17: at most 2,048 B, 40 records); that move is
   host-gated and device-checked (2026-11-17, main's firmware beside it:
   PSRAM main's to the byte at every `D` and join line on the speaker;
   with the headphones linked first and a real stream G5's floors held
   with about 6 KB to spare).
   B1 then found the boot's hold splitting PSRAM's largest free block
   where the first frame or a queue came inside it, and the plan's fix
   A + G (caps over the hold's top blocks, one overflow arena, MARK's
   block by plain `psramAlloc`) and the room's trigger make it main's to
   the byte, device-checked 2026-11-18 on the spare card. Main's #62 is
   taken in (2ff47e0; its test fixed at 9a0532c) and ran with S1 on
   2026-11-19 (E, K, and `D` equal to main 89188f4's); main 987216f
   (#63's hole hint, #64's waits and 4,095 B malloc limit) is merged in
   at 985f4a9 and was device-checked the same day: PSRAM main 987216f's
   to the byte, a failed save on a nearly full card 98-191 ms a try (about
   5.3 s before #63), and in G5's play-before-link order 50,764 B on a
   real stream (the session floor's figure, the owner's call) and
   42,808 B, 200 B under, in silent mode (main 89188f4 alone: 35,916 B).
   The
   lists (S2) and the pages' asks (S3a) are in main; the Library's
   screens (S3b) are built and host-tested, not yet on a device; Now
   Playing's row (S4), the owner's card (S5a, S5b) and the time zone (S6)
   come after them.
