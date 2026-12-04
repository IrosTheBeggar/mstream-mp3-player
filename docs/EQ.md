# Equalizer

A 5-band equalizer on the Bluetooth output: presets and the listener's own
curve, set on Output > Equalizer or with the console's `Q`, applied at once
without a click, and saved. This document records what was built, why it
is shaped as it is, what was measured, and what is left to check on the
device.

**Status: built, host-tested and run on a Core2 on main's tree
(2026-12-03, by the owner's hand: "working well"), as it was when first
built (2026-11-09).** The filters, the curve, the ramps, the
precut, the setting's word, the NVS key (schema 7), the Output tab's row
and page in ten languages, the console's `Q` and its bench, and the stats
line's `eq=` are all in the firmware, and `pio run -e core2` builds with
every guard passing (IRAM unchanged).

On the device with this tree's build (section 10.1), by hand, the console
only read:
- the page: 40 taps acted on with no music and 20 with it; 10 that had
  nothing to do (a + with its band at +12, the Level row) did nothing;
  21 saves;
- 4 min streamed to headphones with 20 changes on the way: no underrun,
  nothing clipped, the callbacks' gap 24-27 ms, 5.57 % of core 0;
- BTC_TASK's stack, read for the first time: 1,528 B of its 8,192 used;
- a stream's start and a resume after a pause, each with a curve on.

Not run on this tree's build: a restart with a curve saved, a band at
-12, the bench (`Qb`), and section 10.2's note 3. No word on clicks was
asked for apart from the run's verdict, and no click was reported.

On the device with the build of 2026-11-09 (section 10.2), all passed:
- the bench: 4.70 % of a core at 240 MHz with Loudness, 7.06 % at 160;
- 10 min of Loudness streamed to headphones: 4.99 % of core 0, no
  underrun, the callbacks' gap as with the equalizer off, no clipping;
- the scripted click test on the device's side;
- the 0.13.0 unit's migration and the save across a restart;
- the console, and the page in German and Japanese.

Not run on the device then (section 10.2 note 3): the page's - and + at
the ends, a resume with a curve on, and heavier loads (the page drawing,
the Dance tab, a weak link, 160 MHz).

**Brought onto main's tree on 2026-12-03** (it was built on 0.14.0's, 380
commits back, and never committed there). What is not the code that ran
on the device in November, host-tested and built first and then run by
hand that evening (section 10.1 says what that run reached):
- **The page** is an object of its own (`ui/EqPage`), as each page of the
  Output tab is since the pages' untangling; what a tap does and which
  rows a change draws again moved into `lib/core/EqView` (`tap()`,
  `changedRows()`), host-tested. A tap steps from the pass's snapshot (a
  tap is a pass of its own), no longer from a copy the page kept.
- **A row that is a control only where the finger is** (a band's name is
  none, nor a sign at its end) is the list's touch rules' question now
  (`lib/core/ListTouch`, `Host::pressable(row, x, rightEdge)`).
- **The peak's sweep** (`eqcurve::peakDb()`, section 5) was rewritten: no
  libm call a point (it made 1,280 `powf` and 256 `tanf` and `expf` calls
  a curve, and ran twice a change), a closer look around each top (a top
  between two points could go unseen, its curve with no precut), and the
  curve's word is worked out once a change (`EqSettings` hands BtSink the
  word).
- **The schema** is 7, shared with the search keys (section 7), not 6.
- **The console's `Q`** is `EqSettings::command()`; `uiOe` opens the page.
- **The filters**: `EqStage`'s kernel (`runBand`, `runBandMoving`), its
  ramps, its bypass and its place in `BtSink::onData` are the code that
  ran. Around the kernel, three things are not: the input's gain is
  worked out by `expf` (it was a `powf`), a channel's silence clears that
  channel's memory by itself (section 6), and leaving the bypass no
  longer designs the flat curve again (its coefficients are already
  there; that design was the callback's deepest stack).
- **An independent review of the audio path** (2026-12-03: every curve's
  precut against a dense search, the stage under sanitizers with hostile
  sequences, two threads, a search for the worst ramps) found no crash,
  no NaN, no race, no stuck state and no step in the output. What it
  found is in sections 5 and 6: a precut missed on 51 of the 9,765,625
  curves (fixed: the closer look), a ramp's level (measured, written down
  and pinned in test_eq, not changed), one silent channel's denormals
  (fixed), and the corner at a far ramp's ends (written down).

- Built: `lib/core/EqCurve` (the bands, presets, response, peak and words),
  `lib/core/EqStage` (the audio side: the filters, the bypass, the ramps),
  `lib/core/EqView` (the page's rows, texts, taps and what a change draws
  again), `src/app/EqSettings` (the setting: NVS, BtSink, the log, `Q`,
  `Qb`), BtSink's data callback and stats, Output > Equalizer
  (ui/EqPage, and its row on ui/OutputPage), the list's rule for a row
  with room between its controls (lib/core ListTouch), schema 7 (lib/core
  NvsLayout, app/NvsSchema, app/NvsLater's `putU32`), 18 strings in every
  language.
- Host tests: test_eq (26 cases: the curve against a dense search in
  double, the stage against the exact filters in double, clicks at every
  point a change can land and through the device click test's fast part,
  calls of any size, bypass, restarts, silence, clipping, the words, a
  curve's text, a tone's level through the worst ramps found, the corner
  at a far ramp's ends, the two channels apart and one of them silent,
  and any sequence of words, restarts and calls), test_output_chain (the
  stage in the chain: flat
  is bit-exact through every event, and again after a curve played),
  test_nvs_layout
  (schema 7 and the migration matrix), test_ui_output (the page's model:
  its rows and texts, what a tap does and where a row is a control, the
  rows a change draws again), test_list_touch (a row with room before its
  controls), test_ui_library and test_ui_strings (every text in its room,
  every language).

## 1. Decisions

| Question | Decision | Why (section) |
|---|---|---|
| Where it runs | On the Bluetooth output, in the data callback, after the volume and before the sleep timer's fade | Changes heard at once; the tap and the ring untouched (2) |
| Which output | Bluetooth only | The speaker is a small mono driver on core 1 (2) |
| Bands | 5: a low shelf (labelled 60 Hz), peaks at 230, 910 and 3.6 kHz, a high shelf (labelled 14 kHz); -12 to +12 dB in 1 dB steps | A graphic EQ's labels, flat when all are equal (3) |
| The filters | Simper's trapezoidal state-variable filter in float, not ESP-DSP's biquad | ESP-DSP's direct form II is -60..-67 dBFS of noise on bass (4) |
| Boosts | Played less the curve's own peak (the precut) | The chain never adds level (5) |
| Changes | A flat curve is a bypass; ramps of ~93 ms with the coefficients moved per frame | No click, bit-exact when off (6) |
| Saved | One u32 in NVS `eq`/`setting`, schema 7 (the search keys' release) | A new key is a schema's (7) |
| UI | Output > Equalizer: Preset, five stepper rows, Level | The list's own rows, no new overlay (8) |

## 2. Where it sits

```
 PcmRing ─► BtSink::onData (Bluedroid's BTC task, core 0, 128 frames a call)
              DeclickReader ─► tap (the beat tracker) ─► GainRamp (volume)
              ─► EqStage ─► FadeStage (sleep timer) ─► SBC
```

- **After the ring, not before it.** The ring holds up to ~1.5 s, so an
  equalizer in the decode task would be heard that much after a tap, and
  it would have to join the gapless cut-back's saved state as the rate
  converter does (`RingFeed::mark()`/`rewind()`). In the output it is
  heard within a callback.
- **After the tap.** The beat tracker, the USB visualizer and the device's
  bit-exact seek checks (SEEK.md section 17, the speaker's tap against a PC
  decode) keep seeing the music as decoded.
- **After the volume.** At a low software volume its peaks have the room
  the volume made, so it clips less. With absolute volume the gain stage
  is the fixed -2 dB headroom, and the precut (section 5) keeps the curve
  under that.
- **A stream's restart** (the listener heard silence: `StreamRestart`)
  restarts it with the gain stage and the reader: the curve at once, the
  filters' memory cleared, nothing to ramp from.
- **Bluetooth only.** M5.Speaker sums to mono into a small speaker, where a
  bass boost mostly adds distortion, and its pump runs on core 1 with the
  decoder and the UI. The page's header says so ("for headphones").

## 3. The bands

`EqCurve`'s `kBand`: a low shelf at 120 Hz (Q 0.7071, slope 1), RBJ
peaking filters at 230, 910 and 3600 Hz (Q 0.7), a high shelf at 6 kHz
(Q 0.7071). They carry a 5-band graphic EQ's labels: 60, 230, 910, 3.6k
and 14k.

A shelf's design frequency is its half-gain point, so shelves at 60 Hz and
14 kHz (the labels) left gaps beside them: all five at +6 dB were 1.37 to
7.03 dB from 40 Hz to 16 kHz (5.7 dB of ripple, whatever the peaks' Q). A
search over the shelves' corners, their Q and the peaks' Q (MEASURED on the
host, the digital filters' response in double) put the low shelf near the
geometric mean of 60 and 230 Hz (117 Hz, used as 120) and the high shelf at
6 kHz, below its geometric mean with 3.6 kHz (7.1 kHz), which measured
flatter (1.68 against 1.85 dB of ripple):

| All five at +6 dB, 40 Hz to 16 kHz | Each band alone at +6, at its label |
|---|---|
| 5.92 to 7.60 dB (1.68 dB of ripple) | 5.6 (60 Hz: the shelf's full gain is below it), 6.0, 6.0, 6.0, 6.0 dB |

test_eq keeps both (under 1.8 dB; each band 5.5 to 6.05 dB at its label).

The presets (`presetGains()`), from 60 Hz up: Off (flat), Bass boost
(+6 +3 0 0 0), Treble boost (0 0 0 +3 +6), Vocal (-2 0 +3 +3 0), Loudness
(+5 +2 0 +2 +4), Less bass (-6 -3 0 0 0), and Custom, the listener's own.

## 4. The filters

The first plan was ESP-DSP's biquad (`dsps_biquad_sf32_ae32`: the
framework links ESP-DSP, and its ESP32 kernel is 9 instructions a sample).
A host harness ran each structure in float32 against the same structure in
double with the same coefficients (the arithmetic's own noise), on full-
scale sines, pink noise at -10 and -40 dBFS and a bass mix, through the
five bands (MEASURED; dBFS RMS of the error; the int16 rounding at the end
alone is -101.2):

| Structure | Bass +12, 30 Hz sine | Bass +12, 60 Hz | Flat, 30 Hz | Bass +12, pink -10 dBFS |
|---|---|---|---|---|
| Direct form II (ESP-DSP's) | -67.4 | -73.5 | -66.9 | -78.1 |
| Transposed direct form II | -85.9 | -91.0 | exact | -93.6 |
| Direct form I | -83.3 | -90.2 | -88.3 | -93.0 |
| **Simper's SVF** | **-127.5** | **-130.5** | **exact** | **-139.1** |

Direct form II keeps the poles' gain in its state: at 60 Hz the state is
~10^4 times the signal, so float's 24 bits leave ~-60 dB, on bass, even
with the curve flat. The SVF's states are the size of the signal, it takes
coefficients that move every sample smoothly (section 6), and a flat band
is exact (m1 = m2 = 0). Through EqStage, int16 out, against the exact
filters in double: -100.9 to -101.4 dBFS on the worst cases (test_eq's
`test_noise_floor`): the filters add nothing above the int16 rounding.

The SVF (Simper, "SvfLinearTrapOptimised2"): g = tan(pi f / fs), k = 1/Q,
a1 = 1/(1 + g(g + k)), a2 = g a1, a3 = g a2; per sample v3 = x - ic2,
v1 = a1 ic1 + a2 v3, v2 = ic2 + a2 ic1 + a3 v3, ic1 = 2 v1 - ic1,
ic2 = 2 v2 - ic2, out = x + m1 v1 + m2 v2. A bell: k = 1/(Q A), m1 =
k(A^2 - 1); a low shelf: g / sqrt(A), m1 = k(A - 1), m2 = A^2 - 1; a high
shelf: g sqrt(A), its m0 = A^2 taken out (the precut's gain carries it),
m1 = k(1 - A)/A, m2 = 1/A^2 - 1. A = 10^(dB/40). The same analog prototype
and prewarp as the RBJ biquad: test_eq checks the stage's steady response
against the RBJ filters' within 0.05 dB.

**The kernel** is plain C++ (`EqStage::runBand`), both channels in one
pass so their chains overlap. EqStage.cpp's functions are compiled at -O2
on the ESP32 (a pragma; the rest of the build is -Os, and GCC leaves the
constructor there): 31 instructions a stereo frame and band under the
zero-overhead `loop` instruction, 14 of them `madd.s` (with 2 `mul.s`, 2
`sub.s`, 4 `neg.s`, 2 `mov.s`, 6 loads and stores and an add), no spills.
At -Os it was 33 (5 loads and stores, two adds, a jump and a branch: -Os
left this loop, its trip count a variable, unrotated, with its test at the
top). The whole steady path, the conversions to and from float included,
went from ~233 instructions a frame to ~206 (the five bands' loops 165 ->
155, `filter()`'s conversions 68 -> 51) and from ~1.56 cycles an
instruction to ~1.24: 42 % more cycles at -Os (section 9). The float
operations are the same at both levels (the same fused multiply-adds,
operand order aside): the output is bit for bit the same.

## 5. The precut: never adds level

The curve plays less its own peak: `peakDb()` (a sweep of 384 points from
16 Hz to 20 kHz on the analog prototypes, stable in float, with a closer
look around each top; reading a peak 0.00002 dB low at worst on 60,000
random curves against a dense search in double, MEASURED on the host
2026-12-03), plus 0.01 dB, rounded up to the quarter dB in the word.
Without the 0.01 dB, 0.4 % of curves had a precut a hair under their true
peak on the first grid (-5 -5 -10 +12 -3: 10.25 against 10.256 dB at
3,679 Hz, a tone there 0.006 dB louder than it went in); test_eq checks
every precut against the dense search, and prints how low the sweep read
at worst.

**The closer look** closes a hole the 0.01 dB could not: a curve's top
lies between two points of the sweep, up to 0.0051 dB above the higher
(MEASURED, the sweep alone), and when the curve is under 0 dB at both
points and a hair above between them, the sweep saw no peak at all and
the curve got no precut: -8 -11 -7 +2 -9 topped 0.00044 dB above 0 dB
(found on 300,000 random curves, 2026-12-03; the first grid had it too).
Inaudible, and 2 dB under any clipping, but the rule is "never above 0
dB". So around each point that tops its neighbours and is within 0.02 dB
of the highest so far, the sweep looks again 16 times as closely; on
those 300,000 curves no response is above its precut now, inside the
sweep's range or outside it (0 to 16 Hz, 20 kHz to Nyquist: the 0.01 dB
covers a shelf's last 0.005 dB there). 0.3 % of curves get a quarter dB
more precut than the sweep alone gave them; the presets' are the same
(6.25, 6.25, 3.5, 5.25 dB; all five at +12: 15.75). A curve that only
cuts has no precut, exactly (no band of it rises above 0 dB, so `peakDb()`
doesn't sweep it); with a boost that its neighbours' cuts outweigh,
`peakDb()` takes under 1e-5 dB as float's rounding (a shelf's cut alone
once read 1e-6 dB above 0 at its far end, and got a 0.25 dB precut).

The sweep runs on the loop, once a change (a tap on the page, the
console's `Q`, the boot's read): `EqSettings` works the curve's word out
and hands it to BtSink as it is. Its points are evenly apart in the log
of the prewarped frequency, so each is the one before times a constant,
and all of a band that depends on its gain alone is worked out before the
sweep: a point is a few multiplications and a division a band, and no
libm call. (As first built it was 256 points 1/25 octave apart in the
frequency itself, each with a `tanf` and an `expf`, and a `powf` and a
`sqrtf` a band: 1,280 `powf` calls a curve, and the curve was packed
twice a change, in `EqSettings` and again in `EqStage::set()`. Its cost
on the device was never measured, nor is the new one's by itself: in the
run of 2026-12-03 no tap on the page, the sweep and its two log lines
included, was a slow event, 35 ms.)

So the response
is at or below 0 dB everywhere: a boost
lowers everything else, the boosted band keeps the level it had, and the
listener makes up the rest with the volume. The output chain's rule holds,
at every frequency: its stages never add level (test_eq: no tone near full
scale comes out louder, through any preset or 12 random curves;
test_output_chain: a tone at Bass boost's peak, 44 Hz, is no louder than
through the chain without it). All five at +12 is the worst: 15.66 dB.

**During a ramp the rule holds only nearly** (the review of 2026-12-03,
MEASURED on the host; test_eq pins each figure). The gains and the precut
move on a straight line in dB, and two things let a little more level
through than either curve does:
- **The line's precut is not the peak of the curve between.** The peak is
  only nearly convex in the gains: on 200 random pairs the line is at
  most 0.086 dB under it, but on the worst line found (480,000 random
  pairs and a climb from the worst: +2 -5 -12 +6 -12 to +10 -8 +10 +8 +8)
  it is 0.23 dB under, at 3.5 kHz, a third of the way. A change mid-ramp
  starts its line from the point the ramp had reached; on 150 random such
  lines the precut stayed above the peak (+0.013 dB at worst).
- **The filters' memory lags the input's gain.** The precut is applied on
  the way in, so while it rises a boosting band still adds from memory
  that holds the louder input. The worst found: -12 +12 -12 -11 +9 to +2
  +12 +11 +7 -12, a 231 Hz tone 0.75 dB over its input 19 ms into the
  ramp (and 0.71 dB at 16 Hz on another line).
- **What a tap can do:** between two presets, 0.001 dB at worst (all 30
  pairs); on a band's 1 dB step, nothing; from a preset to the listener's
  own curve or back, what that curve allows (Less bass to +12 +7 -8 -11
  -12: 0.41 dB at 45 Hz; -11 +3 -12 +1 0 to Off: 0.18 dB).
- **What it costs:** nothing is heard as a click (section 6), and nothing
  clips: the stage's hottest input is the gain stage's -2 dB (its
  headroom, `vol::kHeadroomQ15`), and 0.75 dB over that is 1.25 dB under
  full scale. With the headroom taken away (the console's `h<n>`) a
  full-scale tone would be held at full scale for up to ~20 ms of such a
  ramp, and counted.
- **Not done:** the precut on the way out of the filters instead of in
  (the memory's lag would go; the kernel that ran on the device would
  change), and a guard on the line for the first term (section 11).

A peak that the filters' phase shifts raise (a square wave's edges through
a treble boost) can still pass full scale: it is held there (saturated,
never wrapped), and counted (`EqStage::clipped()`, the stats line).

## 6. Changes without a click

- **Flat is a bypass**: nothing runs, the audio passes bit-exact
  (test_eq; through the whole chain in test_output_chain, every event).
- **Out of the bypass** the filters run 512 frames (~12 ms) with the flat
  curve first, which passes the audio exactly, so their memory settles on
  the music; then the curve ramps in.
- **Ramps** take 4,096 frames (~93 ms). The coefficients are designed at
  each 128-frame block's end and moved there frame by frame, and so is the
  input's gain. With a step per block instead, a 24 dB swing was a 2,355
  LSB spike in the second difference of a 100 Hz tone at 20,000 (a click);
  per frame, 13 (the tone's own is ~4; the ramp's start bends the
  envelope, it never steps it). A ramp back to flat ends in the bypass.
- **A change while one is under way** starts from where the stage is: a
  new curve mid-warm replaces the one waiting (flat mid-warm goes straight
  back to the bypass: nothing was heard), mid-ramp a new line from the
  ramp's point. test_eq lands changes at every such point (out of the
  bypass, mid-warm to a curve and to flat, mid-ramp to a curve and to flat,
  from steady): 11 at worst on the same measure.
- **How smooth is a ramp?** The measure is the tone's second difference (a
  step of s LSB in the waveform reads s). The sequences above read 11 at
  worst, a 100 Hz tone at 20,000's own being ~4. Between two curves far
  apart the ramp's two ends read more: its slope starts and stops at
  once, and a treble boost passes that corner more than it passes the
  tone (-12 -12 +12 +12 +12 to +12 +8 +7 +7 +12: 39; 41 at worst found,
  with a second change mid-ramp; Less bass to +12 +12 0 +12 +12, one tap:
  21). A corner in the envelope, not a step: the step per block was
  2,355. A ramp that eases in and out would take it away (section 11).
- **Calls of any size**: a call longer than 128 frames is cut into blocks;
  steady, the output is the same bit for bit in 1-, 100-, 128-, 333- and
  512-frame calls, and a ramp in 512-frame calls is the 128-frame one's.
- **Silence**: a channel's block of zeros once its filters have rung down
  (under 1e-3 of an LSB) clears their memory, and with both channels so
  the block skips the filters: a pause costs nothing and no denormal
  lingers. Each channel by itself since 2026-12-03: with one silent while
  the other played (a track with a dead channel), the silent one's memory
  decayed into denormals and stayed there for as long as the other went
  on (MEASURED on the host; whether the ESP32's FPU is slower on them was
  never measured, and no longer matters).

## 7. The setting, NVS and the console

`EqSetting`: the preset, and the listener's own curve (kept while a preset
plays, so Custom comes back as they left it). A band's step from a preset
makes Custom from the preset's curve (`stepBand()`).

**NVS** `eq`/`setting`, a u32 (`packSetting()`): the preset in bits 0-3,
the custom gains 5 bits each from bit 4 (-12 as 0), 1 in bit 29. Absent,
or a word `unpackSetting()` refuses (a later firmware's preset or bits, 0),
reads as Off (`nvslayout::eqFrom()`). Queued at each change and written
once the taps rest (app/NvsLater: its queue has room for this 13th key,
and its values are u32s now). **Schema 7** is schema 6's keys, the search
keys' `ui`/`search_keys` and this one: the search keys took 7 first, no
release has had 7 yet, and what ships in one release shares a number
(ARCHITECTURE.md, "NVS: the rules"; schema 6's `touch_off`, `plays` and
`clock` do). `migrate(6, 7)` does nothing; 0.15.0 leaves a schema-7 NVS as
it is and never reads the key. A build of main from between the two wrote
7 with no `eq` namespace: the same number, the equalizer off. (As first
built, on 0.14.0's tree, it was schema 6. If a release ships 7 before the
equalizer does, it takes 8: `kCurrent`, a paragraph, and the matrix's rows
in test_nvs_layout.)

**The log**, one line each change and at boot:

```
[eq] Bass boost: +6 +3 0 0 0 dB, precut 6.25 dB (ui)
[eq] off: flat, the audio as it is (none saved: off)
```

**The console's `Q`** (`EqSettings::command()`): `Q` the status (the setting, the curve, the precut,
whether the stage filters, the samples held at full scale, their own
curve); `Qoff`, `Qbass`, `Qtreble`, `Qvocal`, `Qloudness`, `Qlessbass`,
`Qcustom` a preset; `Q6,3,0,0,0` (or `Q-2 0 3 3 0`) their own curve, from
60 Hz up; `Qb` the bench (section 9); `Q?` the list. A change is the
page's: applied, saved, logged.

**The stats line**: `[stats] bt ... btc_stack_free=<bytes>`, what the data
callback's task (Bluedroid's BTC_TASK, 8,192 B) has never used of its
stack (0 before the first callback: the task is noted there), beside
`btapp_stack_free=`; and by the setting: `eq=off` (a flat
curve), or with a curve `eq=<share>%/clip=<n>`, the stage's share of a
core in the data callback since the last line and the samples it held at
full scale since boot, or `eq=on/no-audio` when no callback ran since the
last line (no stream: the curve applies at the next one). `Q` says the
same of the stage: filtering, in its bypass, or not on the setting yet (no
audio since the change).

## 8. Output > Equalizer

The Output tab's row after Pair new headphones: **Equalizer** (three
sliders drawn as its icon), the preset under it, a chevron. Its page:

| Row | Shows | A tap |
|---|---|---|
| Preset | the curve that plays ("+6 +3 0 0 0 dB"); the preset's name in a pill | the next preset |
| 60 Hz ... 14 kHz | the band's name (Bass, Low mids, Mids, Presence, Treble); [-] the gain [+] | on [-] or [+]: -1 or +1 dB (Custom from the preset's curve). A sign at its end (+12, -12) is dim, and a touch there or on the band's name neither lights nor ticks (ListView's `pressableAt()`) |
| Level | "Lowered so nothing clips" (the curve rises above 0 dB somewhere) or "Full: nothing to lower"; the precut ("-6.25 dB") as text | nothing (no control) |

The header: "Equalizer", "for headphones". A tap's change applies at once
(the next callback ramps to it) and the rows it changed are drawn again
from the next pass's snapshot, which the next tap steps from (a tap is a
pass of its own). What a tap does (`eqview::tap()`), where a row is a
control at all (`eqview::pressable()`: the same rule, so a touch lights
and ticks exactly where a tap would change something) and which rows a
change draws again (`eqview::changedRows()`) are lib/core's, host-tested
in test_ui_output; `ui/EqPage` draws the rows and hands a tap's setting to
`UiHost::setEq()`. The console's `uiOe` opens the page over the Output
tab's root. The rooms (UiText's `kEq*`): the Preset and Level rows'
text 172 px before a 112 px pill, a band's text 132 px before the 152 px
stepper. 18 strings, in all ten languages (machine translations, like the
rest: a native speaker's review is owed); test_ui_library and
test_ui_strings fit every one, the labels in each language's numbers
("3,6 kHz").

## 9. Cost

- **CPU** (measured: `Qb` on a Core2, 2026-11-09), on core 0 (Bluedroid's
  BTC task, which also encodes SBC):

  | | cycles a stereo frame | at 240 MHz | at 160 MHz |
  |---|---|---|---|
  | Loudness, steady | 256.0 | **4.70 %** of a core | 7.06 % |
  | ramping (~93 ms after a change) | 426.0 | 7.83 % | 11.70 % |
  | flat (the bypass) | 0.3 | 0.00 % | 0.01 % |

  The same cycles at both clocks (256.3 and 424.3 at 160): the loop never
  leaves the cache. At -Os (the build's level) steady was 362.7 cycles,
  6.67 % at 240, and ramping 509.4: hence the -O2 pragma (section 4). The
  first estimate, 4.5-5.5 % at 240, counted ~187 instructions a frame at
  1.3-1.6 cycles each; the build ran ~233 at ~1.56 at -Os (the count was
  what missed) and runs ~206 at ~1.24 at -O2. A flat curve
  costs a word's load and a compare per call; a ramp adds the
  coefficients' design per block and their per-frame moves. For scale: the
  rate converter's 48 kHz route measures 5.8-5.9 % (on core 1). ESP-DSP's
  published direct form II biquad is 17,442 cycles a 1,024 samples (~17 a
  sample) on the ESP32: the SVF costs more a sample (~25 a sample and band
  here, the conversions included) and was chosen for section 4's 40-60 dB.

  In a stream the stats line's `eq=` read a median 4.99 % of core 0 on
  the first build (10 min of Loudness, 2026-11-09) and 5.57 % on this
  tree's (4 min, 2026-12-03, another track, the page in use for part of
  it): section 10.1 note 1 says what is and is not known of the 0.6
  points. `Qb` has not been run on this tree's build; the kernel
  (`runBand`, `runBandMoving`) and `filter()`'s two loops compile to the
  first build's instructions (the two files built side by side with one
  set of flags).
- **RAM** (MEASURED on the build, 2026-12-03, against main without the
  equalizer): internal RAM 1,432 B more for good. `.bss` is 1,352 B
  larger: BtSink went from 608 B to 1,944, `EqStage` (1,324 B, most of it
  the 128-frame float block), its two counters and the callback's task.
  `.data` is 80 B larger: NvsLater's queue (64: 13 entries of 16 B where
  12 of 12 B were, its values u32s now) and `EqSettings` (16). In PSRAM,
  `ui::Ui` is 32 B larger, 9,640 B (the owner's call, byte for byte:
  `EqPage` 28 B and the snapshot's 8, less 4 B of alignment; the carve
  allows 9,716). `Qb` borrows 1.3 KB and 512 B while it runs.
- **IRAM**: none (125,915 of 131,072 B used, main's to the byte: the
  kernel runs from flash, as the rest of the callback always has).
- **Flash**: the image is 16.6 KB larger (4,778,560 B on `core2`, 76 % of
  its slot).
- **Stack** (BTC_TASK, 8,192 B in the framework's sdkconfig, runs the
  callback): at most ~370 B more, from the build's `entry` frame sizes
  (static, not measured): `process` 176 B, then during a ramp `design` 64,
  newlib's `expf` 48 and `__ieee754_expf` 48 and a leaf (~32), or `filter`
  48 and `runBandMoving` 80; a change's first call, `retarget` 96 and
  `pointOf` 48 and a leaf; steady, `filter` 48 and `runBand` 32 and
  libgcc's float divide. (As first built it was ~550 B at worst, not the
  ~400 this section said: the first call out of the bypass designed the
  flat curve again, `retarget` 96, `clear` 64, `design` 64 and `powf`'s
  frames under `process`; and a ramp's gain was a `powf`, two frames
  deeper than the `expf` it is now. The stage calls no other libm routine
  in the callback.) The stats line reads the task's high-water mark since
  2026-12-03, `btc_stack_free=` (section 7). MEASURED that day: 6,664 B
  never used in every line of a 4 min stream with 20 changes and two
  restarts, so BTC_TASK (SBC's encoder, Bluedroid and the equalizer) used
  1,528 B of its 8,192 at most.

`Qb` runs the filters on the loop's core in 128-frame calls on an
internal-RAM block, as the callback does, with the scheduler held through
each call: steady (Loudness), always ramping, and the bypass, 3 s of audio
each, in cycles a frame and % of a core at the clock running.

## 10. Device checks

### 10.1 This tree's build, 2026-12-03

The pull request's head (v0.15.0-90-g63f40fd, ELF 812df3a9) flashed over
main's build on the owner's Core2 (a 1 TB card, 19,671 tracks) and run by
the owner's hand for 7 minutes; the console was only read (no command
sent, no scripted touch). MEASURED, from its log:

| Check | What happened |
|---|---|
| The first boot | `[nvs] schema 7`, no step. `[eq] off: flat, the audio as it is (saved)`: the key the first build wrote on 2026-11-09 was still in NVS, and read back as Off. Internal RAM before the UI: 70,988 B free, 1,328 B under main's last boot (72,316) |
| The page, no music | 40 taps acted on, each with its two log lines: the presets round and round, bands stepped up and down (a - from just beside its pill, a + from the screen's edge, where the panel reads x short). 10 taps changed nothing and logged nothing: 7 on a + with its band at +12, 3 on the Level row. The listener's own curve came back as left after each round of presets |
| Saved | 21 times, `[nvs] saved eq/setting (1 key, 3 ms)`, each once the taps had rested |
| A tap's cost | No tap on the page was a slow event (35 ms). The pass after a preset's tap, which draws up to seven rows again, was a slow one 10 times: 42-43 ms three times with no music, 36-90 ms seven times with it (the page's own part 32-42 ms). After a band's step, never |
| The stream | 4 min to the headphones of section 10.2 (SBC 44.1 kHz, bitpool 2-53; AVRCP absolute volume, so only the gain stage's 2 dB before the stage), an MP3 whose decode took 38-46 % of core 1: `underruns=0`, `breaks=0`, `clip=0`, `gap=` 24-27 ms in 47 lines of 48 |
| Changes while it played | 20, all applied: the presets in turn; Less bass to the listener's own +1 +12 0 +1 -1 (the precut from 0 to 12.25 dB in one ramp); nine 1 dB steps of one band in 2.5 s, as little as 100 ms apart; four more steps |
| `eq=` | With a curve steady, a median 5.57 % of core 0 (5.43-5.80, 31 lines); 7.08 % in the 5 s of a line with 12 changes in them |
| `btc_stack_free=` | 6,664 B in every line of the stream: BTC_TASK used at most 1,528 B of its 8,192, through the ramps and two restarts |
| `restart()` with a curve on | The stream's start with the listener's curve already set, and a resume after a 3.8 s pause (the stream stopped and started again, 318 ms after play was asked for; that line's `gap=` is 1,010 ms): no fault, nothing clipped |
| A track's end | A gapless join with a curve on: nothing in the log but the join |
| Errors | None: no Guru, panic, abort, backtrace or reset. The only `[E]` line is the known `esp_avrc_tg_set_psth_cmd_filter` one at the connection (RELEASE-0.7.0-CHECKS.md) |
| The listener | "Working well", by hand and by ear. No click was reported; no verdict on clicks apart from that was asked for |

1. **`eq=` is 0.6 points over the first build's 4.99 %** (section 10.2),
   on another track and with the page in use for part of it. What is
   known:
   - The steady path's code is the first build's. The two `EqStage.cpp`
     compiled side by side with one set of flags: `runBand` and
     `runBandMoving` are the same instructions, and so are `filter()`'s
     loop into float (16 a frame) and its loop back to int16.
   - This track's decode took 38-46 % of core 1, and the figure rises
     with core 1's load (section 10.2 note 1; that run's tracks' load is
     not in its notes).
   - Not known: the stage's own cycles on this build. `Qb` was not run.
2. **Not covered by this run:**
   - a restart with a curve saved (the boot read the first build's Off;
     the setting left saved is the listener's own +4 +3 0 +2 -1, which
     the next boot's `[eq]` line should say);
   - a band at -12, and a touch on a band's name (none landed on one);
   - the console: `uiOe`, `Q`, `Qb`;
   - section 10.2 note 3's heavier loads: the Dance tab, a weak link,
     160 MHz.

### 10.2 The first build, 2026-11-09

**These are the runs of 2026-11-09, on that day's build**: 0.14.0's tree
with the equalizer as first built (schema 6, the page inside
`ui/OutputPage`, the first peak grid). The filters' kernel and its place
in the callback are the code of section 10.1's run; the page, the list's
touch rule, the peak's sweep and the schema's number are not (the status
at the top says what changed). The log lines quoted are that build's (a
0.15.0 unit updated now logs `schema 6 -> 7`).

Run on a Core2 on 2026-11-09 (a 1 TB card, 19,533 tracks; the build of
EqStage.cpp at -O2), the stream to SPYDRONE headphones (SBC 44.1 kHz,
bitpool 2-53; AVRCP absolute volume, so only the gain stage's 2 dB
headroom before the equalizer: its hottest normal input):

| Check | How | What passes | Result |
|---|---|---|---|
| The CPU | `Qb` at 240 and 160 MHz (`Pcb160`, a restart) | the numbers, recorded here; under ~6 % at 240 steady | **passed** at -O2: 4.70 % (section 9; 6.67 % at -Os did not). The first `Qb` panicked: its block, asked of `MALLOC_CAP_INTERNAL` alone, came from IRAM, where an int16 store is a LoadStoreError; it asks for `MALLOC_CAP_8BIT` too now, and puts its stage in internal RAM the same way (a plain `new` only prefers it) |
| Core 0 while streaming | Loudness on, 10 min of an MP3 to the headphones: the stats line | `eq=` near `Qb`'s, `underruns=0`, `gap=` as with Off (10-30 ms) | **passed** (note 1): `eq=` median 4.99 % (`Qb` 4.70 %), `underruns=0`, `gap=` 25-26 ms (26 with the equalizer off), `clip=0` |
| No click | presets in turn while music plays, and Custom's - and + held at the ends | heard none | in part: the console's presets and fast steps, the device side **passed** (note 2); heard: the listener's verdict is pending. The page's - and + at the ends: not run on the device (note 3) *Since (10.1):* presets and steps by hand with music playing, on this tree's build: "working well", no click reported |
| Off is off | `Qoff`, a track | `eq=off`; as before the equalizer | **passed**: 3 min of a track with the equalizer off, `eq=off`, `gap=` 26 ms, no underrun; after the click test's `Qoff`, `Q`: "the stage in its bypass" |
| Saved | a change, then a restart | `[nvs] saved eq/setting`, then `[eq] ... (saved)` at boot | **passed**: `[nvs] saved eq/setting (1 key, 2 ms)`; `[eq] Loudness: +5 +2 0 +2 +4 dB, precut 5.25 dB (saved)` |
| A 0.13.0 unit | flash over 0.13.0 | `[nvs] schema 5 -> 6: migrated`, the equalizer off | **passed** on a unit at fdd4585 (0.13.0's code: the tag adds only its release notes): `[nvs] schema 5 -> 6: migrated`, `[eq] off: ... (none saved: off)`; its CPU, repeat, Auto DJ, mood filter and touch calibration kept |
| The page | German and Japanese | the rows as test_ui_library measured them | **passed**: English, German and Japanese screenshots (`X`), every row and the header in its room; a scripted tap on 910 Hz's + went to Custom (`[eq] Custom: +5 +2 +1 +2 +4 dB, precut 5.25 dB (ui)`) |
| The console | `Q` with presets, gains, repeats and bad input | as section 7 says | **passed**: a repeat says `unchanged`; 13, three gains and an unknown word are refused; `Q` keeps Custom's curve while a preset plays |

1. **The stream** (3 min of track 1 with the equalizer off, then 10 min
   of Loudness over an MP3, a FLAC and an MP3, all at 240 MHz):
   - `eq=` 4.93-5.13 % but one 4.01 % (a track join: silent blocks
     skip the filters); 6 % over `Qb`. It rises with core 1's decode
     load. The likely causes, not measured: flash and PSRAM share one
     bus with core 1, and the stage's code shares core 0's cache with
     the Bluetooth stack between callbacks.
   - Ramps cost more on the stream than on the bench: solved from the
     click test's mixed windows, ~9-10 % while ramping (`Qb` 7.83 %),
     for ~93 ms a change.
   - `gap=` is 25 ms where the equalizer off reads 26. The stage's ~1.3
     ms a tick lengthens each burst of callbacks and shortens the idle
     wait that `gap=` reports. So `gap=` shows a stall, not a load.
   - `underruns=` counts the ring running dry (core 1's side).
   - What shows the stream kept up: `pos=` ran at real time within 0.05
     % on every track, with ~44,100 frames/s.
   - The heap, BtAppT's stack (3,668 B), `events_dropped=0` and the
     link (active, in range) were the same as with the equalizer off.
   - What no figure here can show:
     - core 0's total load or idle time (no counter for either);
     - BTC_TASK's stack (section 9's static figure, ~400 B then; the
       heaviest path, a design per block through 2 s of changes, ran
       without a fault; the stats line has `btc_stack_free=` since);
     - Bluedroid's own warnings (compiled out: `CONFIG_BT_STACK_NO_LOG`);
     - the stream at 160 MHz (`Qb` only).
2. **The click test** (the Mac sent it while a person listened;
   SPYDRONE at 38/127, a FLAC):
   - At 15:29:00 a 2 s pause as the cue.
   - From 15:29:05 the presets in turn 4 s apart.
   - 60 Hz to +12 dB in 150 ms steps, then 14 kHz, then both down to -12.
   - Bass and Treble in turn every 50 ms for 2 s. Its first step was
     the largest swing: 60 Hz from -12 to +6 dB, the precut 0 to 6.25 dB.
   - Then off.

   Results:
   - All 96 changes were applied in order, none refused.
   - `underruns=0`, `gap=` 25-27 ms (27 also with the equalizer off),
     `clip=0`.
   - 12 NVS saves of the setting, 3 ms each.
   - The same schedule through the stage on the host makes no jump
     above the tone's own second difference (test_eq's
     `test_fast_changes_never_click`, worst 8 against the tone's ~4).
3. **Not covered on the device** in that run (host-tested where said;
   what section 10.1's run reached since is said at each):
   - The page's - and + at +12 and -12: the screen was dark and the
     changes came from the console. On the host, a step there changes
     nothing (test_eq's `test_steps_and_presets`), and a tap there is on
     no control (`eqview::tap()`, test_ui_output's `test_eq_taps`; the
     list then neither lights the sign nor ticks: test_list_touch). The
     console's scripted finger (`uih`, `uit`) could run it with music
     playing, on the page `uiOe` opens. *Since (10.1):* by hand, seven
     taps on a + with its band at +12 changed nothing; -12 not reached.
   - `restart()` with a curve on: a resume after a pause of more than
     3 s, a reconnect, a boot's first stream with a curve saved. The
     2 s pause cue kept the stream going, and the one start and the one
     suspend ran with the equalizer off. Host: test_eq's
     `test_restart_snaps` and test_output_chain's restart from silence.
     *Since (10.1):* a stream's start with a curve set and a resume after
     a 3.8 s pause; a reconnect and a boot's first stream not.
   - Fast changes through flat, as quick taps on the Preset row make
     (it passes Off): host only (`test_changes_never_click`).
   - Heavier loads:
     - the Equalizer page drawing while its ramps run (core 1, the
       shared bus). *Since (10.1):* seven presets tapped with music, the
       page drawing its rows again as each ramp ran: `gap=` 24-27 ms,
       no underrun;
     - the Dance tab's copy of every callback into PSRAM, on core 0;
     - a weak link (rssi was in the golden range throughout);
     - 160 MHz.
   - The stage's output itself: the beat tracker's tap copies the
     audio before the stage, so the bypass's bit-exactness and the
     absence of clicks rest on the host tests and the listener.
   - Core 0's idle share and BTC_TASK's stack high-water mark. The
     framework as built can read both (FreeRTOS run-time stats are on;
     `uxTaskGetStackHighWaterMark` is included). The stack's mark is in
     the stats line since 2026-12-03 (`btc_stack_free=`: section 10.1
     has its first reading); the idle share isn't (section 11).

## 11. Levers, and what is not done

- **A ramp that never adds level** (section 5 says by how much it does):
  the precut applied to the filters' output instead of their input, which
  takes the memory's lag away (and changes the kernel that was measured
  on the device), and a guard on the line's precut, sized by how far
  apart the two curves are, for the 0.23 dB the line can be under.
- **A ramp that eases in and out** (section 6's corner): the line's time
  bent at both ends (its points are designed a block apart already).
- **Cheaper filters** if core 0 needs it (the kernel at -O2 is done:
  section 9): two bands in one pass, the second a frame behind (band k's
  frame n with band k+1's frame n-1: four independent chains where the FPU
  now waits on two); the three upper bands in transposed direct form II
  (its noise there is -110 dBFS or below: section 4's harness), about a
  quarter fewer cycles; an assembly kernel, as the converter's MAC16 one.
- **Core 0 measured, not inferred**: at each stats line,
  `uxTaskGetSystemState()`'s run-time deltas for IDLE0 (core 0's spare
  share) and BTC_TASK (SBC, the equalizer, Bluedroid). (BTC_TASK's stack
  high-water mark is done: `btc_stack_free=`, section 7.) Then section
  10.2 note 3's streams: the Equalizer page open, the Dance tab up, a resume
  with a curve on.
- **The stage's output checked on the device**: a hash of the block
  before and after `process()` while bypassed (equal), and the largest
  second difference after it on a test tone (test_eq's click measure).
- **The speaker**: not wired (section 2).
- **Per-headphones curves**, by the remembered device: not done.
