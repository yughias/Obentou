#include "midi/midi_internal.h"
#include "midi/players.h"
#include "midi/gamate.bin.h"

#include "cores/gamate/interface.h"

#include <stdlib.h>
#include <string.h>

/*
 * Gamate backend: 6502 + AY-3-8910 (the Gamate bios is required).
 *   voice 0..2 -> A, B, C, drums -> noise on C (see midi_ay_frame)
 * Stream registers are the AY register numbers ($4000 + reg).
 *
 * Cartridge layout (cc65 compatible header at $6000):
 *   +00 checksum of $7000-$7FFF, +02 flags, +05 "COPYRIGHT BIT CORPORATION"
 *   +20 jmp reset, +23 jmp nmi, +26 jmp irq (called by the bios with jsr)
 * The bios irq runs at ~135 Hz: a stream frame is one irq. The player and
 * the splash live in the fixed bank at $6000, the stream is read through
 * the $A000-$DFFF window (bank selected writing to $C000).
 */

#define GAMATE_CPU_CLOCK 2216500.0f
#define GAMATE_AY_CLOCK  (GAMATE_CPU_CLOCK / 2.0f)
#define GAMATE_IRQ_RATE  (GAMATE_CPU_CLOCK / 16384.0f)
#define GAMATE_BANK_SIZE 0x4000
#define GAMATE_MAX_BANKS 32


#define GAMATE_LCD_W 160
#define GAMATE_LCD_H 150

static void gamate_frame(midi_stream_t* s, const midi_frame_t* f, const midi_frame_t* p){
    (void)p;
    midi_ay_frame(s, f, GAMATE_AY_CLOCK);
}

static bool gamate_build(const midi_stream_t* s, const midi_score_t* score, archive_t* out){
    size_t data_len;
    u8* data = midi_stream_data(s, (GAMATE_MAX_BANKS - 1) * GAMATE_BANK_SIZE, &data_len);
    size_t rom_size = (size_t)midi_rom_banks(data_len, GAMATE_BANK_SIZE, 1, 2) * GAMATE_BANK_SIZE;
    u8* rom = calloc(rom_size, 1);

    // bank 0: player (codegen/midi/gamate.s) and splash bitmap, then the stream
    memcpy(rom, assets_midi_gamate_bin, sizeof(assets_midi_gamate_bin));
    splash_t sp;
    splash_create(&sp, GAMATE_LCD_W, GAMATE_LCD_H, score->title);
    for(int y = 0; y < GAMATE_LCD_H; y++)
        for(int xb = 0; xb < 32; xb++)
            rom[GAMATE_PLAYER_BITMAP - 0x6000 + y * 32 + xb] = splash_byte(&sp, xb, y);
    splash_free(&sp);
    memcpy(rom + GAMATE_BANK_SIZE, data, data_len);

    u16 sum = 0;                                         // checksum of $7000-$7FFF
    for(int i = 0x1000; i < 0x2000; i++)
        sum += rom[i];
    rom[0] = sum & 0xFF;
    rom[1] = sum >> 8;

    midi_add_rom(out, score->title, "bin", rom, rom_size);
    free(data);
    free(rom);
    return true;
}

const midi_backend_t midi_backend_gamate = {
    .core = "GAMATE",
    .description = "Gamate (bios required): AY 3 tone + noise",
    .needs_bios = true,
    .cfg = {
        .n_voices = 3,
        .has_drums = true,
        .min_freq = 30.0f,
        .max_freq = 4000.0f,
        .fps = GAMATE_IRQ_RATE,
    },
    .init_regs = midi_ay_init_regs,
    .frame = gamate_frame,
    .build = gamate_build,
};
