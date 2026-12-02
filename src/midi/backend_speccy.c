#include "midi/midi_internal.h"
#include "midi/players.h"
#include "midi/speccy.bin.h"

#include "cores/speccy/interface.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

/*
 * ZX Spectrum backend: AY-3-8912 (128K style ports $FFFD/$BFFD).
 *   voice 0 -> A, voice 1 -> B, voice 2 -> C
 *   drums  -> noise on channel C (the tone of C is muted during the hit)
 * Stream registers are the AY register numbers.
 *
 * The output is a 48K .z80 snapshot: the splash is written directly in the
 * screen memory, the player runs at $5B00 with an IM 2 handler, the stream
 * follows at $6000.
 */

#define AY_CLOCK 1750000.0f

#define SPECCY_STACK  0x5FFE
#define SPECCY_RAM_START   0x4000
#define SPECCY_RAM_SIZE    0xC000

static int ay_level(float vol){
    if(vol <= 0.0f)
        return 0;
    int att = midi_roundf(-20.0f * log10f(vol) / 3.0f);
    return midi_clampi(15 - att, 1, 15);
}

void midi_ay_init_regs(midi_stream_t* s){
    midi_stream_write(s, 7, 0x3F);          // mixer: everything off
    for(int ch = 0; ch < 3; ch++)
        midi_stream_write(s, 8 + ch, 0x00);
}

static void ay_tone(midi_stream_t* s, int ch, const midi_voice_t* v, float clock){
    if(!v->on){
        midi_stream_update(s, 8 + ch, 0);
        return;
    }
    int tp = midi_clampi(midi_roundf(clock / (16.0f * v->freq)), 1, 0xFFF);
    midi_stream_update(s, ch * 2, tp & 0xFF);
    midi_stream_update(s, ch * 2 + 1, tp >> 8);
    midi_stream_update(s, 8 + ch, ay_level(v->vol));
}

/* voices 0..2 on A, B, C; drums replace the tone of C while they sound */
void midi_ay_frame(midi_stream_t* s, const midi_frame_t* f, float clock){
    const midi_drum_t* d = &f->drum;
    u8 mixer = 0x3F;

    ay_tone(s, 0, &f->voices[0], clock);
    ay_tone(s, 1, &f->voices[1], clock);
    if(f->voices[0].on) mixer &= ~0x01;
    if(f->voices[1].on) mixer &= ~0x02;

    if(d->on){
        u8 period;
        switch(d->kind){
            case MIDI_DRUM_KICK:         period = 28; break;
            case MIDI_DRUM_SNARE:        period = 12; break;
            case MIDI_DRUM_TOM:          period = 20; break;
            case MIDI_DRUM_CYMBAL:       period = 3; break;
            case MIDI_DRUM_HIHAT_OPEN:   period = 2; break;
            default:                     period = 1; break;
        }
        midi_stream_update(s, 6, period);
        midi_stream_update(s, 10, ay_level(d->vol));
        mixer &= ~0x20;
    } else {
        ay_tone(s, 2, &f->voices[2], clock);
        if(f->voices[2].on) mixer &= ~0x04;
    }
    midi_stream_update(s, 7, mixer);
}

static void speccy_frame(midi_stream_t* s, const midi_frame_t* f, const midi_frame_t* p){
    (void)p;
    midi_ay_frame(s, f, AY_CLOCK);
}

static bool speccy_build(const midi_stream_t* s, const midi_score_t* score, archive_t* out){
    u8* ram = calloc(SPECCY_RAM_SIZE, 1);
    #define RAM(addr) ram[(addr) - SPECCY_RAM_START]

    // splash in the screen memory
    splash_t sp;
    splash_create(&sp, 256, 192, score->title);
    for(int y = 0; y < 192; y++)
        for(int xb = 0; xb < 32; xb++)
            RAM(0x4000 | ((y & 0xC0) << 5) | ((y & 0x07) << 8) | ((y & 0x38) << 2) | xb) = splash_byte(&sp, xb, y);
    splash_free(&sp);
    memset(&RAM(0x5800), 0x38, 0x300);              // black ink on white paper

    // player (codegen/midi/speccy.s, with its im 2 table) and the stream
    memcpy(&RAM(SPECCY_PLAYER_CODE), assets_midi_speccy_bin, sizeof(assets_midi_speccy_bin));
    midi_fit_stream(s, 0x10000 - SPECCY_PLAYER_STREAM, &RAM(SPECCY_PLAYER_STREAM));
    #undef RAM

    // uncompressed .z80 v1 snapshot
    size_t size = 30 + SPECCY_RAM_SIZE;
    u8* z80 = calloc(size, 1);
    z80[6] = SPECCY_PLAYER_CODE & 0xFF;             // PC
    z80[7] = SPECCY_PLAYER_CODE >> 8;
    z80[8] = SPECCY_STACK & 0xFF;                   // SP
    z80[9] = SPECCY_STACK >> 8;
    z80[10] = 0x3F;                                 // I
    z80[12] = 7 << 1;                               // white border, uncompressed
    z80[29] = 1;                                    // IM 1 (changed by the player)
    memcpy(z80 + 30, ram, SPECCY_RAM_SIZE);
    free(ram);

    midi_add_rom(out, score->title, "z80", z80, size);
    free(z80);
    return true;
}

const midi_backend_t midi_backend_speccy = {
    .core = "SPECCY",
    .description = "ZX Spectrum: AY 3 tone + noise",
    .cfg = {
        .n_voices = 3,
        .has_drums = true,
        .min_freq = 30.0f,
        .max_freq = 4000.0f,
        .fps = SPECCY_FPS,
    },
    .init_regs = midi_ay_init_regs,
    .frame = speccy_frame,
    .build = speccy_build,
};
