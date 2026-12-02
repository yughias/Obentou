#ifndef __MIDI_PLAYERS_H__
#define __MIDI_PLAYERS_H__

/*
 * Memory layout of the prebuilt MIDI players: sources in codegen/midi,
 * binaries in assets/midi, rebuilt with "make midi-players".
 *
 * Each player copies fixed-size regions (splash tiles/maps/bitmaps, waves,
 * drum samples) from fixed addresses and reads the stream from a fixed
 * address or bank: the backends only fill those regions. The values below
 * must match the .DEFINEs / .equs at the top of each player source.
 */

/* gb.s: bank 0 of an MBC5 rom, stream from bank 1 */
#define GB_PLAYER_TILES      0x1000     /* 256 tiles * 16 bytes */
#define GB_PLAYER_MAP        0x2000     /* 32x32 */

/* gba.s: rom at $08000000 */
#define GBA_PLAYER_WAVES     0x0800     /* 8 waves * 32 signed bytes */
#define GBA_PLAYER_BITMAP    0x1000     /* 240x160 BGR555 */
#define GBA_PLAYER_STREAM    0x14000
/* soft voice k parameters: stream registers GBA_PLAYER_VOICE(k) + 4..9 */
#define GBA_PLAYER_VOICE(k)  (0xC0 + 16 * (k))
#define GBA_PLAYER_RATE      (16777216.0 / 924)

/* nes.s: fixed bank at $C000, stream in the switchable banks from 0 */
#define NES_PLAYER_MAP       0xC800     /* 32x30 + 64 attributes */
#define NES_PLAYER_TILES     0xD000     /* 256 tiles * 16 bytes */
#define NES_PLAYER_DMC       0xE000     /* drum samples, 64 byte aligned */

/* pce.s: $A000-$FFFF = banks 1, 2 (splash) and 0 (player), stream from bank 3 */
#define PCE_PLAYER_TILES     0xA000     /* 448 tiles * 32 bytes */
#define PCE_PLAYER_BAT       0xD800     /* 32x32 words */
#define PCE_PLAYER_MAX_TILES 448

/* gamate.s: bank 0 at $6000, stream from bank 1 at $A000 */
#define GAMATE_PLAYER_BITMAP 0x8000     /* 32 bytes * 150 rows */

/* watara.s: last bank at $C000, stream from bank 0 */
#define WATARA_PLAYER_BITMAP 0xC200     /* 48 bytes * 160 rows */
#define WATARA_PLAYER_ADMA   0xE000     /* drum samples */

/* sms.s: bank 0, stream from bank 2 */
#define SMS_PLAYER_TILES     0x1000     /* 448 tiles * 32 bytes */
#define SMS_PLAYER_MAP       0x4800     /* 32x24 words */
#define SMS_PLAYER_MAX_TILES 448

/* coleco.s: cartridge at $8000 */
#define COLECO_PLAYER_TILES  0x8800     /* 256 tiles * 8 bytes */
#define COLECO_PLAYER_MAP    0x9000     /* 32x24 */
#define COLECO_PLAYER_STREAM 0x9300

/* speccy.s: code at $5B00 of the 48K snapshot */
#define SPECCY_PLAYER_CODE   0x5B00
#define SPECCY_PLAYER_STREAM 0x6000

/* pv1000.s */
#define PV1000_PLAYER_MAP    0x0800     /* 32x24, first 2 columns hidden */
#define PV1000_PLAYER_TILES  0x2000     /* 256 tiles * 32 bytes */
#define PV1000_PLAYER_STREAM 0x4000

/* pacman.s: program rom */
#define PACMAN_PLAYER_VRAM   0x0800     /* image of the tile codes at $4000 */
#define PACMAN_PLAYER_STREAM 0x0C00

#endif
