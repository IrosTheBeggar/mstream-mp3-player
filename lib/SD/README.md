# SD (arduino-esp32 3.3.12, patched)

The Arduino core's SD library, copied from framework-arduinoespressif32
3.3.12 (`libraries/SD`, https://github.com/espressif/arduino-esp32/tree/3.3.12/libraries/SD)
with two files changed, the driver and the library's description, and
one file of the project's added, the write bench's interface. A
library named `SD` in the project's `lib/` comes
before the framework's in PlatformIO's search, so `#include <SD.h>` and
`<sd_diskio.h>` find this copy and the framework's isn't compiled (the
build's dependency graph lists `SD @ 3.3.12+mstream.1`).

Licence: Apache-2.0, as each file's header says
([LICENSES/Apache-2.0.txt](../../LICENSES/Apache-2.0.txt)): "Copyright
2015-2016 Espressif Systems (Shanghai) PTE LTD"; `sd_diskio_crc.c`
"Copyright (c) 2014 Neil Thiessen". THIRD-PARTY-NOTICES.md lists it.

## What changed

- `src/sd_diskio.cpp`: the driver's busy waits (below), the data blocks'
  CRC16 and the console's write bench (further below). Its header says
  so, and every change is marked `mstream-mp3-player:`.
- `src/sd_bench.h`, added: the write bench's interface. The project's own
  file (GPL-3.0-or-later, its header says so), not the framework's.
- `library.properties`: `version=3.3.12+mstream.1` (was `3.3.12`), so the
  dependency graph shows this copy, and `paragraph=` says what it is (was
  the stock library's description). Its other lines are the framework's.

Every other file is the framework's, byte for byte (SHA-256 of the
originals in 3.3.12; the two changed files' before the change):

| File | SHA-256 |
|---|---|
| SD.cpp | 9728e9fd4abe200048291384b7ffbf12d2e8fe182f3685171442767565bc4fe0 |
| SD.h | 191d3051c5d8281986ce6a94da9c2291ab4ba365c6d35679720e5f854dd3de1f |
| sd_defines.h | 59073605b7170498247daba456b07788c1bc6a62c21d6738550daec260502e36 |
| sd_diskio.cpp (before the patch) | fda00b53f23d4d93ab63a506b3197f27e24278a3f0d5da9c7590fff5ec37aa05 |
| sd_diskio.h | 6dafcfea585b34ae3bdf0fe92131e0287836ef0a2169b67eadee02de2c8d393a |
| sd_diskio_crc.c | c0305b3157516d016d68751786cbfe318b2367b35231a1016d64d636507efbc3 |
| library.properties (before the change) | 21a453d1653b7076c8f6f28988a22bb5734ba2882ed3691c8746629be9fc3f7c |

The patch (docs/METADATA.md 3.8; the rules are lib/core `SdBusy.h`,
host-tested in test_sd_busy):

- **`sdWait()`**: the card is ready after two bytes of 0xFF in a row. The
  stock loop returned on the first byte that wasn't 0x00, which can be the
  pull-up's bits before a just-selected busy card drives DO, or the byte a
  card sends after a Stop Tran token before its busy starts.
- **The writes wait out the busy before they deselect**: a single block's
  programming after its data response, and a multiple write's after the
  Stop Tran token (its one byte read first). The stock code deselected at
  once and sent CMD13 to a card still busy, whose response loop then took
  the busy line's rising edge for the R1: 0x01 (a write that failed with
  no line), 0x03 or 0x07 ("token error"), 0x0F to 0x7F ("crc error").
- **`ff_sd_status()`** asks CMD13 again once after an R1 with an error bit
  before it reports `STA_NOINIT`, which makes FatFs mount the volume again
  (every open file gone). No answer at all (0xFF) is reported at once.

The write bench (2026-10-19; the console's `gx` and `gxs`, in
src/app/TagConsole.cpp, docs/SWAP-MODE.md section 7):

- **Its timers**, per CMD25: ACMD23, each block's CRC16, the wait for the
  card before each block, the block on the wire, the end (the last
  block's busy, Stop Tran, the card's programming) and the CMD13 after.
  They run only while the bench is on; off, they cost a branch a call.
- **Its counts**: CMD25s and their blocks, R1s with the CRC bit and data
  blocks whose CRC16 failed, and CMD25s cut short by a refused block. The
  last two are counted always.
- **ACMD23's switch**: on unless the bench turns it off.
- **The clock**, read and set uncapped: the mount's 25 MHz cap is the
  stock code's, and the HAL makes 80 MHz / n of what is asked, rounded
  down, so 25 MHz runs at 20.
- **The CID** (CMD10; the enum's `SEND_CID` is SD mode's CMD2) **and the
  CSD** (CMD9), read for the bench's report.

The data blocks' CRC16 (2026-10-20 and 2026-11-30; docs/SWAP-MODE.md
section 7.2.1):

- **The chip's ROM routine.** Each data block's CRC16, written or read,
  is `esp_rom_crc16_be()`'s, through lib/core `SdCrc16` (the ROM's
  routine takes its CRC inverted and gives it back inverted). It was
  `CRC16()`'s from `sd_diskio_crc.c`, a byte a step from a table in
  flash; and from 2026-10-20 to 2026-11-30 two bytes a step from 1 KB
  of tables in RAM, which went for that RAM. The result is the same.
  The driver uses the ROM's routine only once it has given the SD
  spec's figures, asked at the card's first block (else `CRC16()`
  stays). Its pointer to the routine starts on the one that asks, a
  value the linker writes (`constinit`), so there is a routine to call
  whatever order the program's static objects are built in.
  test_sd_crc16 compiles `sd_diskio_crc.c` in and holds the wrapping to
  it, the ROM's published loop standing in for the ROM.
- **The gain:** a block from PSRAM in 53.6 µs for 62.8, and writes and
  reads about 3 % faster in 32 KB pieces: 1.50 MB/s for 1.45, read back
  1.33-1.37 for 1.29-1.32 (MEASURED on the Core2, 2026-11-30, the two
  in one boot). The two bytes a step (51.4 µs) had gained the same.
- **What is unchanged:** `CRC16()` stays for the bench's A/B (`gxc0`
  puts the driver back on it until a restart), and `CRC7()` for the
  commands; `sd_diskio_crc.c` itself is untouched.

Upgrading the Arduino core: compare its `libraries/SD/src/sd_diskio.cpp`
with the hash above. If it changed, copy the new library here and apply
the marked changes again (`sd_bench.h` stays), and `library.properties`' two lines (the
version as the new core's plus `+mstream.1`); or drop this copy if
upstream waits for 0xFF.
