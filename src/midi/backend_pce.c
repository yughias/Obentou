#include "midi/midi_internal.h"
#include "midi/players.h"
#include "midi/pce.bin.h"

#include "cores/pce/interface.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

/*
 * PC Engine backend: HuC6280 PSG, 6 wavetable channels.
 *   voices 0..4 -> channels 0..4 (waveform chosen from the GM program)
 *   drums       -> channel 5 in noise mode
 * Stream registers are the low byte of the PSG address ($0800 + reg); the
 * channel selector ($0800) is handled here.
 *
 * Rom layout (8 KiB banks):
 *   bank 0     player + vectors, mapped at $E000 (MPR7)
 *   bank 1..2  splash tiles and BAT, mapped at $A000-$DFFF (MPR5/6)
 *   bank 3..   stream, read through the $8000-$9FFF window (MPR4)
 */

#define PSG_CLOCK 3579545.0f
#define PCE_BANK_SIZE 0x2000
#define PCE_FIRST_DATA_BANK 3
#define PCE_MAX_BANKS 64


#define AUX_REG(ch, reg) ((ch) * 8 + (reg) - 2)
#define AUX_WAVE(ch) (48 + (ch))

static void psg_select(midi_stream_t* s, int ch){
    midi_stream_update(s, 0x00, ch);
}

static void psg_set(midi_stream_t* s, int ch, u8 reg, u8 value){
    if(s->aux[AUX_REG(ch, reg)] == value)
        return;
    psg_select(s, ch);
    midi_stream_write(s, reg, value);
    s->aux[AUX_REG(ch, reg)] = value;
}

static int psg_volume(float vol){
    if(vol <= 0.0f)
        return 0;
    int att = midi_roundf(-20.0f * log10f(vol) / 1.5f);
    return midi_clampi(31 - att, 1, 31);
}

static void psg_load_wave(midi_stream_t* s, int ch, midi_wave_t wave){
    psg_select(s, ch);
    midi_stream_write(s, 0x04, 0x40);   // reset the write index
    midi_stream_write(s, 0x04, 0x00);
    for(int i = 0; i < 32; i++)
        midi_stream_write(s, 0x06, midi_wave_level(wave, i, 31));
    s->aux[AUX_REG(ch, 4)] = 0x00;
    s->aux[AUX_WAVE(ch)] = wave;
}

static void pce_init_regs(midi_stream_t* s){
    midi_stream_write(s, 0x01, 0xFF);   // main volume
    for(int ch = 0; ch < 6; ch++){
        psg_set(s, ch, 0x04, 0x00);
        psg_set(s, ch, 0x05, 0xFF);
        psg_set(s, ch, 0x07, 0x00);
    }
}

static void pce_tone(midi_stream_t* s, int ch, const midi_voice_t* v){
    if(!v->on){
        psg_set(s, ch, 0x04, 0x00);
        return;
    }
    if(v->trigger){
        midi_wave_t wave = midi_wave_for_program(v->program);
        if(s->aux[AUX_WAVE(ch)] != (int)wave)
            psg_load_wave(s, ch, wave);
    }
    int period = midi_clampi(midi_roundf(PSG_CLOCK / (32.0f * v->freq)), 1, 0xFFF);
    psg_set(s, ch, 0x02, period & 0xFF);
    psg_set(s, ch, 0x03, period >> 8);
    psg_set(s, ch, 0x04, 0x80 | psg_volume(v->vol));
}

static void pce_noise(midi_stream_t* s, const midi_drum_t* d){
    const int ch = 5;
    if(!d->on){
        psg_set(s, ch, 0x04, 0x00);
        return;
    }
    u8 nf;
    switch(d->kind){
        case MIDI_DRUM_KICK:         nf = 0x04; break;
        case MIDI_DRUM_SNARE:        nf = 0x14; break;
        case MIDI_DRUM_TOM:          nf = 0x0C; break;
        case MIDI_DRUM_CYMBAL:       nf = 0x1B; break;
        case MIDI_DRUM_HIHAT_OPEN:   nf = 0x1D; break;
        default:                     nf = 0x1E; break;
    }
    psg_set(s, ch, 0x07, 0x80 | nf);
    psg_set(s, ch, 0x04, 0x80 | psg_volume(d->vol));
}

static void pce_frame(midi_stream_t* s, const midi_frame_t* f, const midi_frame_t* p){
    (void)p;
    for(int ch = 0; ch < 5; ch++)
        pce_tone(s, ch, &f->voices[ch]);
    pce_noise(s, &f->drum);
}

/* --- rom ----------------------------------------------------------------- */

static bool pce_build(const midi_stream_t* s, const midi_score_t* score, archive_t* out){
    splash_t sp;
    if(!midi_splash_tiles(&sp, PCE_WIDTH, 240, score->title, PCE_PLAYER_MAX_TILES))
        return false;

    // $A000-$FFFF: splash (banks 1-2) and player (bank 0), codegen/midi/pce.s
    u8 image[0x6000];
    memcpy(image, assets_midi_pce_bin, sizeof(image));
    #define IMG(addr) (image + (addr) - 0xA000)
    memset(IMG(PCE_PLAYER_TILES), 0, PCE_PLAYER_MAX_TILES * 32);
    for(int t = 0; t < sp.n_tiles; t++)                  // 4bpp, plane 0 only
        for(int r = 0; r < 8; r++)
            *IMG(PCE_PLAYER_TILES + t * 32 + r * 2) = sp.tiles[t][r];
    for(int y = 0; y < 32; y++)
        for(int x = 0; x < 32; x++){
            u16 entry = 0x100 + (y < sp.rows ? sp.map[y * sp.cols + x] : 0);
            *IMG(PCE_PLAYER_BAT + (y * 32 + x) * 2) = entry & 0xFF;
            *IMG(PCE_PLAYER_BAT + (y * 32 + x) * 2 + 1) = entry >> 8;
        }
    #undef IMG
    splash_free(&sp);

    size_t data_len;
    u8* data = midi_stream_data(s, (PCE_MAX_BANKS - PCE_FIRST_DATA_BANK) * PCE_BANK_SIZE, &data_len);
    size_t rom_size = (size_t)midi_rom_banks(data_len, PCE_BANK_SIZE, PCE_FIRST_DATA_BANK, 4) * PCE_BANK_SIZE;
    u8* rom = malloc(rom_size);
    memset(rom, 0xFF, rom_size);
    memcpy(rom, image + 0x4000, PCE_BANK_SIZE);                  // bank 0: $E000
    memcpy(rom + PCE_BANK_SIZE, image, 2 * PCE_BANK_SIZE);       // banks 1-2: $A000
    memcpy(rom + PCE_FIRST_DATA_BANK * PCE_BANK_SIZE, data, data_len);
    midi_add_rom(out, score->title, "pce", rom, rom_size);
    free(data);
    free(rom);
    return true;
}

const midi_backend_t midi_backend_pce = {
    .core = "PCE",
    .description = "PC Engine: 5 wavetable + noise",
    .cfg = {
        .n_voices = 5,
        .has_drums = true,
        .min_freq = 30.0f,
        .max_freq = 4000.0f,
        .fps = PCE_FPS,
    },
    .init_regs = pce_init_regs,
    .frame = pce_frame,
    .build = pce_build,
};
