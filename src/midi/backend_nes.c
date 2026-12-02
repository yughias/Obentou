#include "midi/midi_internal.h"
#include "midi/players.h"
#include "midi/nes.bin.h"

#include "cores/nes/interface.h"

#include <stdlib.h>
#include <string.h>

/*
 * NES backend (UNROM, mapper 2, CHR-RAM).
 *   voice 0 -> pulse 1, voice 1 -> pulse 2, voice 2 -> triangle (bass)
 *   kick/snare/tom -> DMC (synthesized 1 bit delta samples at $E000)
 *   hi-hat/cymbals -> noise
 * Stream registers are the low byte of the APU address ($4000 + reg).
 * The stream is stored in the switchable banks at $8000, the player and the
 * splash in the last (fixed) bank at $C000.
 */

#define NES_CPU_CLOCK 1789773.0f
#define NES_BANK_SIZE 0x4000
#define NES_MAX_BANKS 16


/* --- DMC drum samples ------------------------------------------------- */

#define DMC_RATE_IDX 15
#define DMC_RATE (NES_CPU_CLOCK / 54.0f)
#define DMC_BASE NES_PLAYER_DMC
#define DMC_AMPLITUDE 40.0f

/* 1 bit delta encoding: the DMC output moves by +-2 for every bit */
static size_t dpcm_encode(const float* pcm, int n, u8* out, size_t max){
    int level = 64;
    size_t bytes = 0;
    int bit = 0;
    u8 cur = 0;
    for(int i = 0; i < n && bytes < max; i++){
        float target = 64.0f + pcm[i] * DMC_AMPLITUDE;
        if(target > level){
            cur |= 1 << bit;
            if(level < 126) level += 2;
        } else if(level > 1) {
            level -= 2;
        }
        if(++bit == 8){
            out[bytes++] = cur;
            cur = 0;
            bit = 0;
        }
    }
    if(bit && bytes < max)
        out[bytes++] = cur | (0x55 & (0xFF << bit));
    // length must be 16 * n + 1: pad with +2/-2 pairs
    while(((bytes - 1) & 15) && bytes < max)
        out[bytes++] = 0x55;
    return bytes;
}

static const midi_drum_bank_t* dmc_samples(){
    static midi_drum_bank_t bank;
    return midi_drum_bank(&bank, DMC_RATE, dpcm_encode, 64);
}

static void nes_init_regs(midi_stream_t* s){
    midi_stream_write(s, 0x15, 0x0F); // pulses, triangle, noise on, dmc stopped
    midi_stream_write(s, 0x17, 0x40); // frame counter: 4 step, no irq
    midi_stream_write(s, 0x00, 0x30); // pulses: constant volume 0
    midi_stream_write(s, 0x04, 0x30);
    midi_stream_write(s, 0x01, 0x08); // sweeps off (negate avoids muting)
    midi_stream_write(s, 0x05, 0x08);
    midi_stream_write(s, 0x0C, 0x30); // noise: constant volume 0
    // triangle: control flag set, silenced through the linear counter
    midi_stream_write(s, 0x08, 0x80);
    midi_stream_write(s, 0x0B, 0xF8);
    midi_stream_write(s, 0x10, DMC_RATE_IDX); // dmc: no irq, no loop
    midi_stream_write(s, 0x11, 64);
}

static u8 duty_for_program(int program){
    if(program >= 40 && program <= 79) return 1;  // 25%
    if(program >= 80 && program <= 87) return 0;  // 12.5%
    return 2;                                      // 50%
}

static void nes_pulse(midi_stream_t* s, int ch, const midi_voice_t* v){
    u8 base = ch * 4;
    if(!v->on){
        midi_stream_update(s, base, 0x30);
        return;
    }
    int t = midi_clampi(midi_roundf(NES_CPU_CLOCK / (16.0f * v->freq) - 1.0f), 8, 0x7FF);
    int vol = midi_clampi(midi_roundf(v->vol * 15.0f), 1, 15);
    midi_stream_update(s, base, (duty_for_program(v->program) << 6) | 0x30 | vol);
    midi_stream_update(s, base + 2, t & 0xFF);
    // writing the high timer resets the phase: on new notes or when needed
    if(v->trigger)
        midi_stream_write(s, base + 3, 0xF8 | (t >> 8));
    else
        midi_stream_update(s, base + 3, 0xF8 | (t >> 8));
}

/* the triangle is turned on/off with its linear counter reload value: with
 * the control flag set the counter is reloaded every quarter frame, so $4015
 * stays free for the DMC */
static void nes_triangle(midi_stream_t* s, const midi_voice_t* v){
    if(!v->on){
        midi_stream_update(s, 0x08, 0x80);
        return;
    }
    int t = midi_clampi(midi_roundf(NES_CPU_CLOCK / (32.0f * v->freq) - 1.0f), 2, 0x7FF);
    midi_stream_update(s, 0x0A, t & 0xFF);
    midi_stream_update(s, 0x0B, 0xF8 | (t >> 8));
    midi_stream_update(s, 0x08, 0xFF);
}

static void nes_noise(midi_stream_t* s, const midi_drum_t* d){
    if(!d->on){
        midi_stream_update(s, 0x0C, 0x30);
        return;
    }
    u8 period;
    switch(d->kind){
        case MIDI_DRUM_KICK:         period = 13; break;
        case MIDI_DRUM_SNARE:        period = 7; break;
        case MIDI_DRUM_TOM:          period = 10; break;
        case MIDI_DRUM_CYMBAL:       period = 3; break;
        case MIDI_DRUM_HIHAT_OPEN:   period = 1; break;
        default:                     period = 0; break;
    }
    int vol = midi_clampi(midi_roundf(d->vol * 15.0f), 1, 15);
    midi_stream_update(s, 0x0C, 0x30 | vol);
    midi_stream_update(s, 0x0E, period);
    if(d->trigger)
        midi_stream_write(s, 0x0F, 0xF8);
}

static void nes_dmc(midi_stream_t* s, const midi_drum_t* d){
    if(!d->trigger)
        return;
    const midi_drum_bank_t* b = dmc_samples();
    int k = midi_drum_index(d->kind);
    midi_stream_write(s, 0x11, 64);
    midi_stream_update(s, 0x12, (DMC_BASE - 0xC000 + b->offset[k]) >> 6);
    midi_stream_update(s, 0x13, (b->len[k] - 1) >> 4);
    midi_stream_write(s, 0x15, 0x0F);       // stop the current sample
    midi_stream_write(s, 0x15, 0x1F);       // start
}

static void nes_frame(midi_stream_t* s, const midi_frame_t* f, const midi_frame_t* p){
    (void)p;
    nes_pulse(s, 0, &f->voices[0]);
    nes_pulse(s, 1, &f->voices[1]);
    nes_triangle(s, &f->voices[2]);
    nes_noise(s, &f->drum_hi);   // hi-hat, cymbals
    nes_dmc(s, &f->drum);        // kick, snare, tom samples
}

/* --- rom ----------------------------------------------------------------- */

static bool nes_build(const midi_stream_t* s, const midi_score_t* score, archive_t* out){
    splash_t sp;
    if(!midi_splash_tiles(&sp, NES_WIDTH, NES_HEIGHT, score->title, 256))
        return false;

    // fixed bank: player, splash and dmc samples (codegen/midi/nes.s)
    u8 bank[NES_BANK_SIZE];
    memcpy(bank, assets_midi_nes_bin, NES_BANK_SIZE);
    #define BANK(addr) (bank + (addr) - 0xC000)
    for(int t = 0; t < sp.n_tiles; t++){                // 2bpp, both planes set
        memcpy(BANK(NES_PLAYER_TILES) + t * 16, sp.tiles[t], 8);
        memcpy(BANK(NES_PLAYER_TILES) + t * 16 + 8, sp.tiles[t], 8);
    }
    for(int i = 0; i < 32 * 30; i++)
        *BANK(NES_PLAYER_MAP + i) = (u8)sp.map[i];
    memset(BANK(NES_PLAYER_MAP + 32 * 30), 0, 64);       // attributes
    const midi_drum_bank_t* b = dmc_samples();
    memcpy(BANK(NES_PLAYER_DMC), b->data, b->size);
    #undef BANK
    splash_free(&sp);

    size_t data_len;
    u8* data = midi_stream_data(s, (NES_MAX_BANKS - 1) * NES_BANK_SIZE, &data_len);
    int banks = midi_rom_banks(data_len, NES_BANK_SIZE, 1, 2);
    size_t prg_size = (size_t)banks * NES_BANK_SIZE;
    u8* rom = calloc(16 + prg_size, 1);
    memcpy(rom, "NES\x1A", 4);
    rom[4] = banks;
    rom[6] = 0x20 | 0x01;                                // mapper 2, vertical mirroring, chr ram
    memset(rom + 16, 0xFF, prg_size - NES_BANK_SIZE);
    memcpy(rom + 16, data, data_len);
    memcpy(rom + 16 + prg_size - NES_BANK_SIZE, bank, NES_BANK_SIZE);
    midi_add_rom(out, score->title, "nes", rom, 16 + prg_size);
    free(data);
    free(rom);
    return true;
}

const midi_backend_t midi_backend_nes = {
    .core = "NES",
    .description = "NES/Famicom: 2 pulse + triangle + noise + DMC drum samples",
    .cfg = {
        .n_voices = 3,
        .has_drums = true,
        .split_drums = true,
        .min_freq = 55.0f,
        .max_freq = 4000.0f,
        .fps = NES_FPS,
        .has_bass_voice = true,
        .bass_voice = 2,
    },
    .init_regs = nes_init_regs,
    .frame = nes_frame,
    .build = nes_build,
};
