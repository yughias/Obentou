#include "midi/midi_internal.h"
#include "midi/players.h"
#include "midi/pacman.bin.h"

#include "SDL3/SDL.h"
#include "cores/pacman/interface.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

/*
 * Pac-Man hardware backend: Z80 + Namco WSG (3 wavetable voices).
 *   voices 0..2 -> WSG voices 1..3 (waveform chosen from the GM program),
 *   no noise channel: drums are not played
 * Stream registers are the low byte of the address ($5000 + reg).
 *
 * The output is a full romset with the file names of the "pacman" set
 * recognized by the core, but every file is generated: program roms
 * (player + 12 KiB of stream), our own color/palette proms, the splash
 * tiles and our own waveform prom. The program rom is 16 KiB without
 * banking, long songs are truncated.
 */

#define WSG_RATE (3072000.0f / 32.0f)
#define PACMAN_PRG_SIZE 0x4000
#define PACMAN_COLS 28
#define PACMAN_ROWS 36

/* register layout of the three voices */
static const struct {
    u8 freq;      /* first frequency nibble register */
    u8 nibbles;   /* voice 1 has a 20 bit frequency, voices 2-3 16 bits */
    u8 vol;
    u8 wave;
} wsg_voice[3] = {
    { 0x50, 5, 0x55, 0x45 },
    { 0x56, 4, 0x5A, 0x4A },
    { 0x5B, 4, 0x5F, 0x4F },
};

static void pacman_init_regs(midi_stream_t* s){
    for(int v = 0; v < 3; v++){
        midi_stream_write(s, wsg_voice[v].vol, 0);
        midi_stream_write(s, wsg_voice[v].wave, 0);
    }
    midi_stream_write(s, 0x01, 1);            // sound enable
}

static void pacman_frame(midi_stream_t* s, const midi_frame_t* f, const midi_frame_t* p){
    (void)p;
    for(int i = 0; i < 3; i++){
        const midi_voice_t* v = &f->voices[i];
        if(!v->on){
            midi_stream_update(s, wsg_voice[i].vol, 0);
            continue;
        }
        u32 freq = (u32)midi_clampi(midi_roundf(v->freq * 1048576.0f / WSG_RATE), 1, 0xFFFFF);
        int first = 5 - wsg_voice[i].nibbles;   // voices 2-3 skip the low nibble
        for(int n = 0; n < wsg_voice[i].nibbles; n++)
            midi_stream_update(s, wsg_voice[i].freq + n, (freq >> ((first + n) * 4)) & 0xF);
        if(v->trigger)
            midi_stream_update(s, wsg_voice[i].wave, midi_wave_for_program(v->program));
        midi_stream_update(s, wsg_voice[i].vol, midi_clampi(midi_roundf(v->vol * 15.0f), 1, 15));
    }
}

/* --- rom ----------------------------------------------------------------- */

/* video ram offset of the tile at screen column tx, row ty */
static u16 vram_offset(int tx, int ty){
    int xx = PACMAN_COLS - 1 - tx;
    if(ty < 2) return 0x3C2 + xx + ty * 0x20;
    if(ty >= PACMAN_ROWS - 2) return 0x002 + xx + (ty - PACMAN_ROWS + 2) * 0x20;
    return 0x040 + (ty - 2) + xx * 0x20;
}

/* tile rom: 16 bytes per tile, the hardware draws them rotated */
static void build_tile_rom(const splash_t* sp, u8* rom){
    for(int t = 0; t < sp->n_tiles; t++){
        u8* tile = rom + t * 16;
        for(int r = 0; r < 8; r++){
            for(int c = 0; c < 8; c++){
                if(!(sp->tiles[t][r] & (0x80 >> c)))
                    continue;
                int byte = r >= 4 ? 7 - c : 15 - c;
                u8 mask = 1 << (3 - (r & 3));
                tile[byte] |= mask | (mask << 4);    // color 3
            }
        }
    }
}

static bool pacman_build(const midi_stream_t* s, const midi_score_t* score, archive_t* out){
    splash_t sp;
    if(!midi_splash_tiles(&sp, PACMAN_WIDTH, PACMAN_HEIGHT, score->title, 256))
        return false;
    // program: player (codegen/midi/pacman.s), tile codes, stream
    u8* prg = malloc(PACMAN_PRG_SIZE);
    memset(prg, 0xFF, PACMAN_PRG_SIZE);
    memcpy(prg, assets_midi_pacman_bin, sizeof(assets_midi_pacman_bin));
    memset(prg + PACMAN_PLAYER_VRAM, 0, 0x400);
    for(int ty = 0; ty < PACMAN_ROWS; ty++)
        for(int tx = 0; tx < PACMAN_COLS; tx++)
            prg[PACMAN_PLAYER_VRAM + vram_offset(tx, ty)] = (u8)sp.map[ty * sp.cols + tx];
    midi_fit_stream(s, PACMAN_PRG_SIZE - PACMAN_PLAYER_STREAM, prg + PACMAN_PLAYER_STREAM);
    static const char* prg_names[4] = {"pacman.6e", "pacman.6f", "pacman.6h", "pacman.6j"};
    for(int i = 0; i < 4; i++)
        archive_add_file(out, prg_names[i], prg + i * 0x1000, 0x1000);
    free(prg);

    // colors: 0 black, 1 yellow; palette 0 = black background, yellow text
    u8 colors[32] = { [1] = 0x3F };
    u8 palettes[256] = { [1] = 1, [2] = 1, [3] = 1 };
    archive_add_file(out, "82s123.7f", colors, sizeof(colors));
    archive_add_file(out, "82s126.4a", palettes, sizeof(palettes));

    u8* gfx = calloc(0x1000, 1);
    build_tile_rom(&sp, gfx);
    splash_free(&sp);
    archive_add_file(out, "pacman.5e", gfx, 0x1000);
    memset(gfx, 0, 0x1000);
    archive_add_file(out, "pacman.5f", gfx, 0x1000);  // no sprites
    free(gfx);

    // waveform prom: the 8 shared waves, 4 bit
    u8 waves[256] = {0};
    for(int w = 0; w < MIDI_N_WAVES; w++)
        for(int i = 0; i < 32; i++)
            waves[w * 32 + i] = midi_wave_level(w, i, 15);
    archive_add_file(out, "82s126.1m", waves, sizeof(waves));
    archive_add_file(out, "82s126.3m", (u8[256]){0}, 256);
    return true;
}

const midi_backend_t midi_backend_pacman = {
    .core = "PACMAN",
    .description = "Pac-Man hardware: Namco WSG 3 wavetable voices, no drums",
    .cfg = {
        .n_voices = 3,
        .has_drums = false,
        .min_freq = 30.0f,
        .max_freq = 4000.0f,
        .fps = PACMAN_FPS,
    },
    .init_regs = pacman_init_regs,
    .frame = pacman_frame,
    .build = pacman_build,
};
