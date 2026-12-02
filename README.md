# Obentou (おべんとう)

## General Information

Obentou is a multi system emulator with the goal to collect all the emulators I developed in these years.

## Releases

The emscripten port of Obentou can be found [here](https://yughias.github.io/Obentou).

Releases can be found [here](https://github.com/yughias/Obentou/releases/).

## Supported Core

At the moment the supported cores are:

- [X] Bytepusher (Fantasy 1 Opcode machine)
- [X] GBC (dmg/gbc/mega duck/sgb colorization)
- [X] NES
- [X] PCE (PC-Engine)
- [X] PV1000 (Casio PV-1000)
- [X] TMS80 (TMS9918 + Z80 systems) 
    - [X] Sega 8 Bit (sms/gg/sg1000/sc3000)
    - [X] Coleco Vision (bios required)
- [X] WATARA (Watara Super Vision)
- [X] CHIP-8
- [X] PACMAN (pacman, ms. pacman, jr. pacman and other pacman based arcade boards)
- [X] Space Invaders Arcade
- [X] SPECCY (Zx Spectrum 48k)
- [X] JACE (Jupiter Ace)
- [X] GBA (Gameboy Advance)
- [X] GAMATE

## Features

- [X] Custom bindings for Keyboard/Gamepad
- [X] Turbo mode
- [X] Rewind
- [X] SaveStates
- [X] LoadState on open ROM
- [X] Loading from .zip
- [X] MIDI player using the sound chip of the emulated systems

## MIDI Player

A MIDI file can be played with the sound chip of an emulated system:

```bash
obentou --midi song.mid --core GBC
obentou --midi song.mid --core NES --midi-out song.nes   # also save the generated rom
```

The MIDI file is converted into a rom for the selected core: a small player,
written for the system CPU, shows an "Obentou MIDI player" splash screen and
writes a precomputed stream of values into the sound chip registers once per
frame. Notes are assigned to the channels of the chip (melody and bass have
priority), drums are played with the noise channel; where the chip can play
PCM (NES DMC, Watara audio DMA) kick, snare and toms are synthesized samples. The rom saved with
`--midi-out` runs on other emulators too; romsets (like the Pac-Man one) can be
saved as a single `.zip` (`--midi-out song.zip`).

| Core     | System                | Channels used                          |
|----------|-----------------------|----------------------------------------|
| `GBC`    | Game Boy              | 2 pulse, wave, noise                   |
| `GBA`    | Game Boy Advance      | 2 pulse, wave, noise, 4 software mixed wavetable voices on DMA sound A/B |
| `NES`    | NES / Famicom         | 2 pulse, triangle, noise, DMC drum samples |
| `SEGA`   | Sega Master System    | SN76489: 3 tone, noise                 |
| `COLECO` | ColecoVision          | SN76489: 3 tone, noise (bios required) |
| `PCE`    | PC Engine             | 5 wavetable, noise                     |
| `SPECCY` | ZX Spectrum           | AY: 3 tone, noise                      |
| `GAMATE` | Gamate                | AY: 3 tone, noise (bios required)      |
| `WATARA` | Watara Supervision    | 2 square (right/left), noise, audio DMA drum samples |
| `PV1000` | Casio PV-1000         | 3 square (no volume, coarse pitch)     |
| `PACMAN` | Pac-Man hardware      | Namco WSG: 3 wavetable voices          |

MIDI files are parsed with [TinyMidiLoader](https://github.com/schellingb/TinySoundFont)
(zlib license), the splash screen uses the public domain
[font8x8](https://github.com/dhepper/font8x8).

The players are written in assembly (`codegen/midi`) and their binaries are
committed in `assets/midi`, so building Obentou needs only a C compiler. To
rebuild them after changing a player:

```bash
make midi-players WLA_DIR=/path/to/wla-dx/binaries/ ARM_PREFIX=arm-none-eabi-
```

This needs [WLA-DX](https://github.com/vhelin/wla-dx) (`wla-gb`, `wla-6502`,
`wla-65c02`, `wla-huc6280`, `wla-z80`, `wlalink`) and GNU binutils for ARM
(`arm-none-eabi-as`, `ld`, `objcopy`). On Windows, WLA-DX has prebuilt Win32
binaries and the ARM binutils are available in MSYS2
(`mingw-w64-ucrt-x86_64-arm-none-eabi-binutils`); on Debian/Ubuntu install
`binutils-arm-none-eabi` and build WLA-DX with CMake.

## Screenshots


| ![](imgs/gba.bmp)    | ![](imgs/gbc.bmp)        | ![](imgs/dmg.bmp)        |
|:--------------------:|:------------------------:|:------------------------:|
| Game Boy Advance     | Game Boy Color           | Game Boy                 |
| ![](imgs/pce.bmp)    | ![](imgs/nes.bmp)        | ![](imgs/sms.bmp)        |
| PC Engine            | Famicom                  | Sega Master System       |
| ![](imgs/sgb.bmp)    | ![](imgs/gg.bmp)         | ![](imgs/megaduck.bmp)   |
| Super Game Boy       | Game Gear                | Megaduck                 |
| ![](imgs/pv1000.bmp) | ![](imgs/sg1000.bmp)     | ![](imgs/sc3000.bmp)     |
| PV-1000              | SG-1000                  | SC-3000                  |
| ![](imgs/speccy.bmp) | ![](imgs/jace.bmp)       | ![](imgs/col.bmp)        | 
| Zx Spectrum 48k      | Jupiter Ace              | Coleco Vision            | 
| ![](imgs/pacman.bmp) | ![](imgs/invaders.bmp)   | ![](imgs/gamate.bmp)     |
| Pacman (Arcade)      | Space Invaders (Arcade)  | Gamate                   |
| ![](imgs/watara.bmp) | ![](imgs/ch8.bmp)        | ![](imgs/bp.bmp)         | 
| Watara Supervision   | Chip-8                   | BytePusher (Fantasy CPU) | 

## Build Instructions

### Prerequisites

- Windows OS
- MinGW-w64 installed
- A Bash-like shell (e.g., Git Bash)

### Build Steps

1. Clone the repository.
2. Run the following commands:
    ```bash
    mingw32-make
    ```

After a successful build, an executable named ``obentou.exe`` will be generated.


## Cores that will be supported on the future

No future cores are currently planned.

## Next features

- [ ] Netplay
- [ ] Correct Timing on PCE
