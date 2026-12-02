#include "midi/midi_internal.h"
#include "midi/players.h"
#include "midi/pv1000.bin.h"

#include "SDL3/SDL.h"
#include "cores/pv1000/interface.h"

#include <stdlib.h>
#include <string.h>

/*
 * Casio PV-1000 backend: Z80, 3 square channels without volume control.
 *   voices 0..2 -> square 0..2 (ports $F8-$FA), no drums
 * f = 17.897727 MHz / 1024 / (63 - x): the range is about 277 Hz - 17 kHz
 * and the pitch resolution is coarse, notes are octave shifted in range.
 * Stream registers are the I/O ports.
 *
 * 32 KiB .pv rom: player at $0000, splash tiles at $2000 (rom tile page 1),
 * stream at $4000-$7FFF. The vdp raises several irqs per frame, only the
 * first one (status bit 0) advances the frame counter.
 */

#define PV1000_PSG_CLOCK (17897727.0f / 1024.0f)
#define PV1000_ROM_SIZE 0x8000

static void pv1000_init_regs(midi_stream_t* s){
    for(int ch = 0; ch < 3; ch++)
        midi_stream_write(s, 0xF8 + ch, 0x3F);   // off
    midi_stream_write(s, 0xFB, 0x02);           // enabled, no xor mixing
}

static void pv1000_frame(midi_stream_t* s, const midi_frame_t* f, const midi_frame_t* p){
    (void)p;
    for(int ch = 0; ch < 3; ch++){
        const midi_voice_t* v = &f->voices[ch];
        u8 x = 0x3F;
        if(v->on && v->vol > 0.05f)
            x = midi_clampi(midi_roundf(63.0f - PV1000_PSG_CLOCK / v->freq), 0, 62);
        midi_stream_update(s, 0xF8 + ch, x);
    }
}

static bool pv1000_build(const midi_stream_t* s, const midi_score_t* score, archive_t* out){
    splash_t sp;
    if(!midi_splash_tiles(&sp, PV1000_WIDTH, PV1000_HEIGHT, score->title, 256))
        return false;

    u8* rom = malloc(PV1000_ROM_SIZE);
    memset(rom, 0xFF, PV1000_ROM_SIZE);
    memcpy(rom, assets_midi_pv1000_bin, sizeof(assets_midi_pv1000_bin));   // codegen/midi/pv1000.s
    // the tilemap is 32 columns wide, the first two are not displayed
    for(int y = 0; y < 24; y++)
        for(int x = 0; x < 32; x++)
            rom[PV1000_PLAYER_MAP + y * 32 + x] = (x >= 2 && x < 2 + sp.cols) ? (u8)sp.map[y * sp.cols + x - 2] : 0;
    // rom tiles: 8 unused bytes, then the red, green and blue planes
    for(int t = 0; t < sp.n_tiles; t++){
        u8* tile = rom + PV1000_PLAYER_TILES + t * 32;
        memset(tile, 0, 8);
        for(int plane = 1; plane < 4; plane++)
            for(int r = 0; r < 8; r++)
                tile[plane * 8 + r] = ~sp.tiles[t][r];          // black text on white
    }
    splash_free(&sp);
    midi_fit_stream(s, PV1000_ROM_SIZE - PV1000_PLAYER_STREAM, rom + PV1000_PLAYER_STREAM);
    midi_add_rom(out, score->title, "pv", rom, PV1000_ROM_SIZE);
    free(rom);
    return true;
}

const midi_backend_t midi_backend_pv1000 = {
    .core = "PV1000",
    .description = "Casio PV-1000: 3 square, no volume, no drums",
    .cfg = {
        .n_voices = 3,
        .has_drums = false,
        .min_freq = 280.0f,
        .max_freq = 1200.0f,
        .fps = PV1000_FPS,
    },
    .init_regs = pv1000_init_regs,
    .frame = pv1000_frame,
    .build = pv1000_build,
};
