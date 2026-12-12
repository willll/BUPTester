# BUPTester

A memtest-style checker for Sega Saturn backup memory. It tests the **internal backup RAM** and **backup cartridges**: SRAM cartridges (4, 8, 16 and 32 Mbit) and the flash-based Sega Power Memory. It shows a map of good and bad zones, then reformats the device so games can use it again, and keeps games away from the bad zones it found.

It is also a two-panel save manager: copy, move and delete saves between the internal memory and the cartridge, find saves whose blocks are damaged, recover the intact version of a damaged save and delete what can't be saved.

The BIOS backup library (BUP) works at the save-file level, so it can't tell you which bytes of the chip are bad. BUPTester accesses the memory directly. It uses BUP for the final format and for the bad-block placeholders, so the result is laid out exactly the way games expect.

> **Warning: the test is destructive.** It erases every save on the device you pick. Copy any saves you want to keep to the other device first, with BUPTester's own copy (B) or the BIOS memory manager.

![The save manager: internal memory on the left, cartridge on the right](images/commander.png)

*Screenshots are taken in Mednafen. The damaged saves shown on the diagnose screens were planted for the illustration.*

## Building

You need:

- [SaturnRingLib (SRL)](https://github.com/ReyeMe/SaturnRingLib), cloned with `--recurse-submodules`, plus its Linux dependencies (`make`, `xorriso`, ...).
- An SH2 GCC toolchain that includes the C++ standard library headers (`sh2eb-elf-gcc` or `sh-elf-gcc` on your `PATH`). SRL needs C++23, and a toolchain without libstdc++ fails with `fatal error: concepts: No such file or directory`.

Then build:

```sh
make SRL_INSTALL_ROOT=/path/to/SaturnRingLib
```

`SRL_INSTALL_ROOT` defaults to the path set in `makefile`. Change it there or pass it on the command line.

The build writes these files to `BuildDrop/`:

| File | Use |
|---|---|
| `BUPTEST.cue` + `BUPTEST.bin` | Burning a CD-R, optical drive emulators (Satiator, Rhea, Fenrir) |
| `BUPTEST.iso` | Emulators |

### Checking the logic on a PC

Two native test programs check the code that doesn't need a Saturn:

- `host_test` runs the memory test patterns (`src/memtest.c`) against simulated memory with injected faults (a stuck bit, coupling between two cells, a dead address line), for both the RAM and the flash test, and checks that exactly the right cells are flagged.
- `logic_test` runs the save logic against a fake backup device that behaves like the BIOS: copy, move, the replace prompt, duplicate names, dates, and bad-block placeholders on each device type (including that a format keeps them). It also runs the raw reader on a memory image with a ghost entry, identical copies and broken block lists: recovery (including a ghost the device reads as "ok"), the repair choices, and that removing an entry changes only its first byte. It also checks that sorting by name keeps same-name entries in device order.

```sh
make -C tests
```

### Code layout

| File | Responsibility |
|---|---|
| `src/backup_store.hpp` | `BackupStore`: the interface to a device that stores saves |
| `src/bios_backup_store.*` | `BackupStore` implemented with the BIOS backup library |
| `src/saves.*` | Dates, duplicate names, copy and move |
| `src/bad_blocks.*` | Format and `BAD_BLK` placeholder reservation |
| `src/raw_backup.*` | Reading the save format directly from the device's bytes: entries, block chains, duplicates, recovery |
| `src/memtest.*` | Memory test patterns and the bad-cell map (plain C) |
| `src/device.*` | Detection of the internal memory and the cartridge (ID byte, flash chip) |
| `src/ui/` | Screens: the save manager (`commander`), check and format (`maintenance`), diagnose, inspect and fix (`diagnose`), `details`, shared text helpers with the katakana glyphs |
| `src/main.cxx` | Wires the BIOS-backed stores to the detected devices and starts the save manager |

The code is documented with Doxygen comments. Run `doxygen` in the project folder to generate the HTML documentation in `docs/html/`.

Only `bios_backup_store`, `device` and `ui/` depend on the BIOS, SGL or SRL. The save, bad-block and test logic works through `BackupStore` and memory pointers, which is how the PC tests run it.

## Running

### Mednafen

Enable an emulated backup cartridge to test the cartridge path (Mednafen emulates the SRAM cartridge, ID `0x21`, not the flash Power Memory):

```sh
mednafen -ss.cart backup BuildDrop/BUPTEST.cue
```

Mednafen stores settings passed on the command line in `mednafen.cfg`. To keep your usual `ss.cart` setting, point `MEDNAFEN_HOME` at a separate directory.

### Real hardware

Burn `BUPTEST.cue`/`.bin` to a CD-R, or copy them to an optical drive emulator. To test a cartridge, **insert it before powering on**. The cartridge is detected at boot, and the Saturn's cartridge slot is not safe to use while the console is on.

## Usage

The main screen is a two-panel save manager, in the style of Norton Commander: the internal memory on the left, the cartridge on the right. Each panel lists the saves sorted by name, with their size in bytes (block sizes differ between devices, so bytes compare across panels), and the free block count. The screen runs at 352×240 for 44 text columns. Entries sharing a name stay in device order, so the one the BIOS uses comes first. The bottom lines show the comment, size and date of the save under the cursor, and the result of the last operation. Comments written in half-width katakana are shown with katakana glyphs taken from the free [Misaki font](https://littlelimit.net/misaki.htm) (8×8, by Num Kadoma).

| Button | Action |
|---|---|
| Up/Down, L/R | Move the cursor one line or one page |
| Left/Right | Switch panel |
| A | Mark or unmark the save under the cursor |
| Z | Mark all saves, or unmark them all if all are marked |
| B | Copy the marked saves (or the one under the cursor) to the other panel |
| C | Move them: copy, verify the copy, then delete the original |
| Y | Delete them |
| X | Device details |
| START | Device menu: inspect the save under the cursor, diagnose and fix, check memory, format, details |

Copy, move and delete ask for confirmation (A yes, B no). If a save with the same name already exists on the other device, you're asked whether to replace it (C replaces all). Every copy is read back with the BIOS verify function, and a move only deletes the original once the copy has been verified. A save larger than 32 KB can't be copied: the internal memory couldn't hold it anyway.

`BAD_BLK` placeholders (in red) can't be marked, copied, moved or deleted here.

After a copy or move, the saves that failed stay marked, so you can see them and retry. The message line shows how many failed, and the line under it shows the first error with the BIOS's code (for example 8: the BIOS considers the save broken).

### Duplicate names and broken saves

When the BIOS deletes a save, it only clears an "in use" bit in the save's first block; the name, block list and data stay. If that bit comes back on, for example on a failing memory chip, the old version is listed again under the same name. The BIOS memory manager then shows the save twice. The BIOS reads, copies and deletes only the first entry of a name, which may be the old version whose blocks were since reused by other saves. Then the read fails with code 8, or worse, succeeds and returns the old, partly overwritten data.

BUPTester handles this in three ways:

- Later entries with an already-listed name show as `=` in grey. They can't be marked, copied or deleted, because the BIOS would act on the first one instead.
- **Recovery during a copy.** Before using what the BIOS read, BUPTester reads the device's blocks directly. When the entry the BIOS reads is damaged or refused, it picks the version whose block chain is intact and whose blocks no newer save has reused (the newest if several are intact), and writes that version to the other device, verified as usual. The message says how many saves were recovered. A move keeps the original in that case, because deleting it by name would hit the damaged entry.
- **Diagnose saves and fix** (device menu, see below) shows every entry with its state, and deletes the damaged ones so the BIOS reads the intact version again:

  | State | Meaning |
  |---|---|
  | `intact` | Block chain complete and not reused |
  | `shared` | Intact, shares blocks with another entry of the same name (usually an identical copy) |
  | `reused` | A save of another name with a newer date uses some of its blocks: its data is probably partly lost |
  | `broken` | Its block list is damaged |

  `reused` is judged from save dates. The Saturn clock resets when its battery is weak, so a save written later can carry an older date: treat `reused` as a warning, not a verdict.

Copy what you can to the other device before fixing anything.

### Device menu (START)

![The device menu](images/menu.png)

- **Check memory** runs the destructive memory test, then formats the device and reserves its bad blocks (see below).
- **Format** erases all saves but **keeps the `BAD_BLK` placeholders**: it reads them before formatting and recreates them on the same blocks.
- **Diagnose saves** checks every save on the device and lists them, problems in red. It changes nothing. For each entry it shows:
  - the BIOS read result (`ok`, `err 8`, `-` for a duplicate the BIOS can't address);
  - the state of its block chain read directly from the memory (`intact`, `shared`, `reused`, `broken`; see the table above);
  - `dup` for later entries of a name, otherwise why the chain is broken: `->save n` (its block list points at block n, the first block of another save), `len found/needed` (too few or too many blocks), `->n range`, `repeat n`; or `w/ NAME` when it shares blocks with another save.

  The BIOS can read a save as `ok` whose block list is broken, so the chain state matters too. The second line compares the blocks the BIOS counts as used with the blocks of the saves it lists; when they differ, some saves' blocks look free to the BIOS and a new save could overwrite them. A on a line opens Inspect for that save.

  ![Diagnose saves: an old copy of RPG_DATA_01 the BIOS can't read, a broken block list, duplicate entries](images/diagnose.png)

  **C = fix** lists the entries with a problem and what it proposes for each:
  - `keep, intact`: the name's intact entry. The entries before it are deleted, so the BIOS reads this one again (recovered).
  - `intact, hidden`: the same, but an entry before it is still kept, so the BIOS keeps reading that one. Toggle the earlier entries to delete them if you agree.
  - `delete`: an entry whose block list is broken, or an identical copy of an entry that is kept.
  - `keep`: every other entry, including `reused` ones: their chain is complete, and only the dates say they were overwritten. Toggle them yourself if you know which version is good.

  ![The fix screen: the intact RPG_DATA_01 is kept, the broken entries and the redundant copy are deleted](images/fix.png)


  A toggles an entry, C applies after a confirmation, and the page checks the device again. Deleting clears the entry's "in use" bit, exactly like the BIOS delete, so blocks it shares with other saves stay theirs. On flash cartridges only the first entry of a name can be deleted (through the BIOS). Copy anything you want to keep to the other device first: a save the BIOS still reads may be worth trying in its game even when its chain is broken.
- **Inspect** *save* (first item, for the save under the cursor) shows the BIOS read result and, for each entry with that name, its block chain: how many blocks its size needs and how many were found, what breaks the chain, and which other save shares its blocks. It changes nothing.

  ![Inspect: the first entry is an old copy with a broken chain, the second one is intact](images/inspect.png)
- **Device details** is the same page as X.
- **Size** appears only for a cartridge with an unknown ID: choose its size with Left/Right before checking it.

Both **Check memory** and **Format** show a warning naming the device. Hold **A + C** to go ahead, or press **B** to go back.

### Checking memory

![A finished memory test of the internal memory](images/check.png)

1. **Wait for the test.** The top lines show the current pattern, progress, and the error count. The map below has 512 cells, and each cell covers 1/512 of the device:

   | Cell | Meaning |
   |---|---|
   | `.` grey | Not finished yet |
   | `o` green | Good |
   | `X` red | At least one byte failed |

   The line under the map gives the size of one cell: 64 bytes for internal memory, 1 KB for a 4 Mbit cartridge, up to 8 KB for a 32 Mbit cartridge.
2. **Read the result.** You get **PASS** (no errors) or **FAIL**.
3. **Format.** Press START to format the device. The screen then shows the format result and the free block count reported by the BIOS.
4. **Bad blocks are reserved.** If the test found bad cells, the tester then creates a placeholder save named `BAD_BLKnnnn` (comment `DO NOT DEL`) over each bad area, so games never store data there. `nnnn` is the first bad block. The screen shows how many blocks were reserved, or an error in red if they could not be (more than 32 bad cells, or a bad format header in cell 0).
5. Press START to go back to the save manager.

To keep your saves, copy them to the other device first, check the memory, then copy them back.

The internal memory test takes a few seconds. A 4 Mbit SRAM cartridge takes about two minutes, and larger cartridges take proportionally longer. The flash test makes 4 programming passes of about 20 to 40 seconds each.

### Device details (X)

![Device details of a 512 KB SRAM cartridge](images/details.png)

**X** shows what the hardware and the BIOS report for the device of the active panel, and **B** goes back:

- type (internal SRAM, SRAM cartridge, or flash with its Atmel chip), size, cartridge ID, flash sector size;
- format state, block size, free and total blocks;
- number of saves, split into game saves and `BAD_BLK` placeholders;
- the failed blocks reserved by an earlier run, read back from the `BAD_BLK` placeholders.

### Keeping bad blocks out of use

The Saturn backup format has no bad-block table, so the placeholders are ordinary saves. They stay as long as nobody deletes them or formats the device with another tool, such as the BIOS memory manager or a game. BUPTester's own Format keeps them. If they're lost, check the device again with BUPTester: it re-tests, re-formats and recreates them.

Each placeholder starts on the good block just before a bad area, so its directory entry is on good memory, and covers the bad blocks with data only. A bad cell costs its blocks plus one good block (about 1.25 KB per bad cell on a Power Memory).

## What is tested

### Internal memory and SRAM cartridges

Every pattern runs over the whole device. Most are written in full first, then read back.

| Pattern | Catches |
|---|---|
| Address-in-address, then its inverse | Stuck or shorted address lines, aliasing (a smaller chip mirrored into a larger range) |
| March C- with data backgrounds `00`, `55`, `33`, `0F` | Stuck bits, transition faults, coupling between cells and between bits of the same byte |
| Pseudo-random, then its inverse | Data-dependent faults the regular patterns miss |

### Flash cartridges (Sega Power Memory)

The Power Memory (670-5847) reports cartridge ID `0x01` and uses an Atmel AT29C040A flash chip, not SRAM (the BIOS also supports the AT29C040, with 512-byte sectors). Flash is written a whole sector (256 or 512 bytes) at a time, each write takes about 10 ms, and each sector only survives a limited number of rewrites. A per-byte March test would damage it and could not work. The flash test instead programs every sector with 4 patterns (address, its inverse, pseudo-random, its inverse) and reads each one back. It loads each sector in one burst with interrupts masked, like the BIOS, and waits for the chip to finish by polling bit 7. A sector that never finishes counts as bad. Each sector is rewritten only 4 times per run.

### Detection

The tester reads the cartridge ID byte at `0x24FFFFFF` and decodes it like the BIOS: `0x21` to `0x24` are 4 to 32 Mbit SRAM, and `0x01` is 4 Mbit flash, whose chip ID (and so sector size) is read with the Atmel product-ID command sequence. If the BIOS sees a cartridge with any other ID, the menu lists it with a `?` and you choose its size with Left/Right. Backup data is on the odd bytes only, for both internal memory (`0x00180001`) and cartridges (`0x04000001`).

## Limitations

- Floppy drive backup memory is not supported.
- The test makes one pass and does not loop.
- It does not check that data survives a power-off, so a weak cartridge battery is not detected.
- Bad cells are known per map cell, so a placeholder reserves the whole cell, not only the failing bytes.
- Mednafen cannot run the flash test; it was checked on a real Saturn with a Power Memory cartridge.
- Saves are not backed up before the test: copy them to the other device first.
- A panel lists the first 256 saves of a device.
- Save names are shown in ASCII only. Comments also show half-width katakana; other bytes, such as two-byte Shift-JIS, show as `?`.
