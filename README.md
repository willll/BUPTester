# BUPTester

A memtest-style checker for Sega Saturn backup memory. It tests the **internal backup RAM** and **backup cartridges** (4, 8, 16 and 32 Mbit) byte by byte, shows a map of good and bad zones, and then reformats the device so games can use it again.

The BIOS backup library (BUP) works at the save-file level, so it can't tell you which bytes of the chip are bad. BUPTester accesses the memory directly. It uses BUP only for the final format, so the result is laid out exactly the way games expect.

> **Warning: the test is destructive.** It erases every save on the device you pick. Copy any saves you want to keep to another device first, for example with the BIOS memory manager.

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

### Checking the test logic on a PC

The pattern engine (`src/memtest.c`) is plain C. The PC test runs it against simulated memory with injected faults (a stuck bit, coupling between two cells, a dead address line) and checks that exactly the right cells are flagged:

```sh
make -C tests
```

## Running

### Mednafen

Enable an emulated backup cartridge to test the cartridge path:

```sh
mednafen -ss.cart backup BuildDrop/BUPTEST.cue
```

Mednafen stores settings passed on the command line in `mednafen.cfg`. To keep your usual `ss.cart` setting, point `MEDNAFEN_HOME` at a separate directory.

### Real hardware

Burn `BUPTEST.cue`/`.bin` to a CD-R, or copy them to an optical drive emulator. To test a cartridge, **insert it before powering on**. The cartridge is detected at boot, and the Saturn's cartridge slot is not safe to use while the console is on.

## Usage

1. **Pick a device.** Use Up/Down, then press START. The menu lists the internal memory and, if one is detected, the backup cartridge with its size.
2. **Confirm.** The warning screen names the device that will be erased. Hold **A + C** to start. Press **B** to go back.
3. **Wait for the test.** The top lines show the current pattern, progress, and the error count. The map below has 512 cells, and each cell covers 1/512 of the device:

   | Cell | Meaning |
   |---|---|
   | `.` grey | Not finished yet |
   | `o` green | Good |
   | `X` red | At least one byte failed |

   The line under the map gives the size of one cell: 64 bytes for internal memory, 1 KB for a 4 Mbit cartridge, up to 8 KB for a 32 Mbit cartridge.
4. **Read the result.** You get **PASS** (no errors) or **FAIL**.
5. **Format.** Press START to format the device. The screen then shows the format result and the free block count reported by the BIOS. If the test found bad cells, a warning says saves on this device may get corrupted.
6. Press START to go back to the menu.

The internal memory test takes a few seconds. A 4 Mbit cartridge takes about two minutes, and larger cartridges take proportionally longer.

## What is tested

Every pattern runs over the whole device. Most are written in full first, then read back.

| Pattern | Catches |
|---|---|
| Address-in-address, then its inverse | Stuck or shorted address lines, aliasing (a smaller chip mirrored into a larger range) |
| March C- with data backgrounds `00`, `55`, `33`, `0F` | Stuck bits, transition faults, coupling between cells and between bits of the same byte |
| Pseudo-random, then its inverse | Data-dependent faults the regular patterns miss |

The tester detects backup memory from the cartridge ID byte (`0x21` to `0x24`). Backup data is on the odd bytes only, for both internal memory (`0x00180001`) and cartridges (`0x04000001`).

## Limitations

- Floppy drive backup memory is not supported.
- The test makes one pass and does not loop.
- It does not check that data survives a power-off, so a weak cartridge battery is not detected.
- Saves are not backed up before the test.
