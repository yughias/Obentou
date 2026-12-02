#include "midi/midi_internal.h"
#include "midi/players.h"
#include "midi/watara.bin.h"

#include "cores/watara/interface.h"

#include <stdlib.h>
#include <string.h>

/*
 * Watara Supervision backend: 65C02, 2 square channels + noise.
 *   voice 0 -> square right, voice 1 -> square left
 *   kick/snare/tom -> audio DMA (4 bit samples at $E000, fixed bank)
 *   hi-hat/cymbals -> noise
 * Stream registers are the low byte of the I/O address ($2000 + reg).
 *
 * Rom up to 128 KiB: the player and the splash are in the last bank (fixed
 * at $C000), the stream is read through the $8000-$BFFF window selected
 * with bits 5-7 of $2026 (bit 0 keeps the vblank NMI enabled).
 */

#define WATARA_CPU_CLOCK 4000000.0f
#define WATARA_BANK_SIZE 0x4000
#define WATARA_MAX_BANKS 8
#define WATARA_VRAM_STRIDE 0x30


/* --- audio DMA drum samples ------------------------------------------- */

#define ADMA_RATE (WATARA_CPU_CLOCK / 256.0f)   /* 15.6 kHz, divider 0 */
#define ADMA_BASE WATARA_PLAYER_ADMA
#define ADMA_CTRL 0x0C                         /* both sides, divider 0 */

/* unsigned 4 bit samples, two per byte (high nibble first); the output is
 * 0 when the dma is idle, so each sample ramps from/to 0 around 7.5 */
static size_t adma_encode(const float* pcm, int n, u8* out, size_t max){
    const int ramp = 32;
    int total = n + 2 * ramp;
    size_t bytes = 0;
    for(int i = 0; i < total && bytes < max; i += 2){
        u8 nib[2];
        for(int j = 0; j < 2; j++){
            int k = i + j;
            float v;
            if(k < ramp) v = 7.5f * k / ramp;
            else if(k < ramp + n) v = 7.5f + 7.0f * pcm[k - ramp];
            else if(k < total) v = 7.5f * (total - k) / ramp;
            else v = 0.0f;
            nib[j] = (u8)midi_clampi(midi_roundf(v), 0, 15);
        }
        out[bytes++] = (nib[0] << 4) | nib[1];
    }
    // the length counter works in 16 byte units, pad with silence
    while((bytes & 15) && bytes < max)
        out[bytes++] = 0x00;
    return bytes;
}

static const midi_drum_bank_t* adma_samples(){
    static midi_drum_bank_t bank;
    return midi_drum_bank(&bank, ADMA_RATE, adma_encode, 16);
}

static void watara_adma(midi_stream_t* s, const midi_drum_t* d){
    if(!d->trigger)
        return;
    const midi_drum_bank_t* b = adma_samples();
    int k = midi_drum_index(d->kind);
    u16 addr = ADMA_BASE + b->offset[k];
    midi_stream_write(s, 0x18, addr & 0xFF);
    midi_stream_write(s, 0x19, addr >> 8);
    // units of 16 bytes; the first fetch already decrements the counter
    midi_stream_write(s, 0x1A, midi_clampi((int)(b->len[k] / 16) + 1, 1, 255));
    midi_stream_update(s, 0x1B, ADMA_CTRL);
    midi_stream_write(s, 0x1C, 0x00);       // start
}

static void watara_init_regs(midi_stream_t* s){
    for(int ch = 0; ch < 2; ch++){
        midi_stream_write(s, 0x12 + ch * 4, 0x00);
        midi_stream_write(s, 0x13 + ch * 4, 0x00);
    }
    midi_stream_write(s, 0x2A, 0x00);
    midi_stream_write(s, 0x29, 0x00);
}

static u8 duty_for_program(int program){
    if(program >= 40 && program <= 79) return 1;   // 25%
    if(program >= 80 && program <= 87) return 0;   // 12.5%
    return 2;                                      // 50%
}

static void watara_square(midi_stream_t* s, int ch, const midi_voice_t* v){
    u8 base = 0x10 + ch * 4;
    if(!v->on){
        midi_stream_update(s, base + 2, 0x00);
        return;
    }
    int freq = midi_clampi(midi_roundf(WATARA_CPU_CLOCK / (32.0f * v->freq)), 3, 0x7FF);
    int vol = midi_clampi(midi_roundf(v->vol * 12.0f), 1, 12);
    midi_stream_update(s, base, freq & 0xFF);
    midi_stream_update(s, base + 1, freq >> 8);
    // continuous mode: the length counter is ignored
    midi_stream_update(s, base + 2, 0x40 | (duty_for_program(v->program) << 4) | vol);
}

static void watara_noise(midi_stream_t* s, const midi_drum_t* d){
    if(!d->on){
        midi_stream_update(s, 0x2A, 0x00);
        return;
    }
    u8 idx;
    switch(d->kind){
        case MIDI_DRUM_KICK:         idx = 9; break;
        case MIDI_DRUM_SNARE:        idx = 5; break;
        case MIDI_DRUM_TOM:          idx = 7; break;
        case MIDI_DRUM_CYMBAL:       idx = 2; break;
        case MIDI_DRUM_HIHAT_OPEN:   idx = 1; break;
        default:                     idx = 0; break;
    }
    int vol = midi_clampi(midi_roundf(d->vol * 10.0f), 1, 10);
    midi_stream_update(s, 0x28, (idx << 4) | vol);
    // enabled, both sides, continuous, 15 bit lfsr: the write resets the lfsr
    if(d->trigger)
        midi_stream_write(s, 0x2A, 0x1F);
    else
        midi_stream_update(s, 0x2A, 0x1F);
}

static void watara_frame(midi_stream_t* s, const midi_frame_t* f, const midi_frame_t* p){
    (void)p;
    watara_square(s, 0, &f->voices[0]);
    watara_square(s, 1, &f->voices[1]);
    watara_noise(s, &f->drum_hi);   // hi-hat, cymbals
    watara_adma(s, &f->drum);       // kick, snare, tom samples
}

/* --- 65C02 player ------------------------------------------------------- */

static bool watara_build(const midi_stream_t* s, const midi_score_t* score, archive_t* out){
    // last bank: player (codegen/midi/watara.s), splash bitmap and drum samples
    u8 bank[WATARA_BANK_SIZE];
    memcpy(bank, assets_midi_watara_bin, WATARA_BANK_SIZE);
    splash_t sp;
    splash_create(&sp, WATARA_WIDTH, WATARA_HEIGHT, score->title);
    for(int y = 0; y < 160; y++)                         // 2bpp, first pixel in the low bits
        for(int xb = 0; xb < WATARA_VRAM_STRIDE; xb++){
            u8 b = 0;
            for(int i = 0; i < 4; i++)
                if(splash_pixel(&sp, xb * 4 + i, y))
                    b |= 3 << (i * 2);
            bank[WATARA_PLAYER_BITMAP - 0xC000 + y * WATARA_VRAM_STRIDE + xb] = b;
        }
    splash_free(&sp);
    const midi_drum_bank_t* b = adma_samples();
    memcpy(bank + WATARA_PLAYER_ADMA - 0xC000, b->data, b->size);

    // the stream starts at bank 0, the player is the last bank
    size_t data_len;
    u8* data = midi_stream_data(s, (WATARA_MAX_BANKS - 1) * WATARA_BANK_SIZE, &data_len);
    size_t rom_size = (size_t)midi_rom_banks(data_len, WATARA_BANK_SIZE, 1, 2) * WATARA_BANK_SIZE;
    u8* rom = malloc(rom_size);
    memset(rom, 0xFF, rom_size);
    memcpy(rom, data, data_len);
    memcpy(rom + rom_size - WATARA_BANK_SIZE, bank, WATARA_BANK_SIZE);
    midi_add_rom(out, score->title, "sv", rom, rom_size);
    free(data);
    free(rom);
    return true;
}

const midi_backend_t midi_backend_watara = {
    .core = "WATARA",
    .description = "Watara Supervision: 2 square (right/left) + noise + DMA drum samples",
    .cfg = {
        .n_voices = 2,
        .has_drums = true,
        .split_drums = true,
        .min_freq = 65.0f,
        .max_freq = 4000.0f,
        .fps = WATARA_FPS,
    },
    .init_regs = watara_init_regs,
    .frame = watara_frame,
    .build = watara_build,
};
