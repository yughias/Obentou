#include "midi/midi_internal.h"
#include "midi/players.h"
#include "midi/gb.bin.h"
#include "midi/gba.bin.h"

#include "cores/gbc/interface.h"
#include "cores/gbc/mbc.h"
#include "cores/gba/interface.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

/*
 * Game Boy and Game Boy Advance backends (same 4 channel PSG).
 *   voice 0 -> CH1 pulse, voice 1 -> CH2 pulse, voice 2 -> CH3 wave (bass)
 *   drums   -> CH4 noise
 *
 * Game Boy: DMG compatible MBC5 rom, stream registers are the low byte of
 * the I/O address ($FF00 + reg). Bank 0 holds the player and the splash,
 * the stream starts at bank 1.
 *
 * Game Boy Advance: stream registers are the low byte of the
 * I/O address ($04000000 + reg), the splash is a mode 3 bitmap. The rom is
 * read without banking. No Nintendo logo is stored in the header.
 * Voices 3..6 are software mixed wavetable voices played on DMA sound A
 * (voices 3-4) and B (voices 5-6); registers $C0-$FB of the stream are
 * their parameters in iwram.
 */

typedef struct gb_apu_map_t {
    u8 nr10, nr11, nr12, nr13, nr14;
    u8 nr21, nr22, nr23, nr24;
    u8 nr30, nr31, nr32, nr33, nr34;
    u8 nr41, nr42, nr43, nr44;
    u8 nr50, nr51, nr52;
    u8 wave;
    u8 wave_load;   /* NR30 value while the wave ram is written */
} gb_apu_map_t;

static const gb_apu_map_t gb_map = {
    0x10, 0x11, 0x12, 0x13, 0x14,
    0x16, 0x17, 0x18, 0x19,
    0x1A, 0x1B, 0x1C, 0x1D, 0x1E,
    0x20, 0x21, 0x22, 0x23,
    0x24, 0x25, 0x26,
    0x30, 0x00
};

static const gb_apu_map_t gba_map = {
    0x60, 0x62, 0x63, 0x64, 0x65,
    0x68, 0x69, 0x6C, 0x6D,
    0x70, 0x72, 0x73, 0x74, 0x75,
    0x78, 0x79, 0x7C, 0x7D,
    0x80, 0x81, 0x84,
    // the wave ram written is the bank not selected for playback
    0x90, 0x40
};

static const u8 wave_table[16] = {
    0x01, 0x23, 0x45, 0x67, 0x89, 0xAB, 0xCD, 0xEF,
    0xFE, 0xDC, 0xBA, 0x98, 0x76, 0x54, 0x32, 0x10
};

static void psg_init_regs(midi_stream_t* s, const gb_apu_map_t* m){
    midi_stream_write(s, m->nr52, 0x80); // sound on
    midi_stream_write(s, m->nr50, 0x77); // master volume
    midi_stream_write(s, m->nr51, 0xFF); // all channels on both sides
    midi_stream_write(s, m->nr10, 0x00); // no sweep
    midi_stream_write(s, m->nr12, 0x00); // DACs off
    midi_stream_write(s, m->nr22, 0x00);
    midi_stream_write(s, m->nr42, 0x00);
    midi_stream_write(s, m->nr30, m->wave_load);
    for(int i = 0; i < 16; i++)
        midi_stream_write(s, m->wave + i, wave_table[i]);
    midi_stream_write(s, m->nr32, 0x00);
    midi_stream_write(s, m->nr30, 0x80);
}

static u8 duty_for_program(int program){
    // strings/brass/reeds sound better with a thinner pulse
    if(program >= 40 && program <= 79) return 0x40;
    if(program >= 80 && program <= 87) return 0x00;
    return 0x80;
}

static void psg_pulse(midi_stream_t* s, const gb_apu_map_t* m, int ch, const midi_voice_t* v, const midi_voice_t* pv){
    u8 nr1 = ch ? m->nr21 : m->nr11;
    u8 nr2 = ch ? m->nr22 : m->nr12;
    u8 nr3 = ch ? m->nr23 : m->nr13;
    u8 nr4 = ch ? m->nr24 : m->nr14;

    if(!v->on){
        if(pv && pv->on)
            midi_stream_write(s, nr2, 0x00);
        return;
    }

    int x = midi_clampi(midi_roundf(2048.0f - 131072.0f / v->freq), 0, 2047);
    if(v->trigger){
        int vol = midi_clampi(midi_roundf(v->base_vol * 15.0f), 1, 15);
        u8 env = (vol << 4) | (v->percussive ? 0x03 : 0x00);
        midi_stream_update(s, nr1, duty_for_program(v->program));
        midi_stream_write(s, nr2, env);
        midi_stream_update(s, nr3, x & 0xFF);
        midi_stream_write(s, nr4, 0x80 | (x >> 8));
    } else {
        midi_stream_update(s, nr3, x & 0xFF);
        if((s->shadow[nr4] & 0x07) != (x >> 8))
            midi_stream_write(s, nr4, x >> 8);
    }
}

static void psg_wave(midi_stream_t* s, const gb_apu_map_t* m, const midi_voice_t* v, const midi_voice_t* pv){
    if(!v->on){
        if(pv && pv->on)
            midi_stream_write(s, m->nr32, 0x00);
        return;
    }

    int x = midi_clampi(midi_roundf(2048.0f - 65536.0f / v->freq), 0, 2047);
    u8 level = v->vol > 0.4f ? 0x20 : (v->vol > 0.15f ? 0x40 : 0x60);
    midi_stream_update(s, m->nr32, level);
    if(v->trigger){
        midi_stream_update(s, m->nr33, x & 0xFF);
        midi_stream_write(s, m->nr34, 0x80 | (x >> 8));
    } else {
        midi_stream_update(s, m->nr33, x & 0xFF);
        if((s->shadow[m->nr34] & 0x07) != (x >> 8))
            midi_stream_write(s, m->nr34, x >> 8);
    }
}

static void psg_noise(midi_stream_t* s, const gb_apu_map_t* m, const midi_drum_t* d){
    if(!d->trigger)
        return;
    u8 poly, period;
    switch(d->kind){
        case MIDI_DRUM_KICK:         poly = 0x64; period = 1; break;
        case MIDI_DRUM_SNARE:        poly = 0x34; period = 2; break;
        case MIDI_DRUM_TOM:          poly = 0x55; period = 2; break;
        case MIDI_DRUM_CYMBAL:       poly = 0x11; period = 4; break;
        case MIDI_DRUM_HIHAT_OPEN:   poly = 0x00; period = 3; break;
        default:                     poly = 0x00; period = 1; break;
    }
    int vol = midi_clampi(midi_roundf(d->base_vol * 15.0f), 1, 15);
    midi_stream_write(s, m->nr42, (vol << 4) | period);
    midi_stream_update(s, m->nr43, poly);
    midi_stream_write(s, m->nr44, 0x80);
}

static void psg_frame(midi_stream_t* s, const gb_apu_map_t* m, const midi_frame_t* f, const midi_frame_t* p){
    psg_pulse(s, m, 0, &f->voices[0], p ? &p->voices[0] : NULL);
    psg_pulse(s, m, 1, &f->voices[1], p ? &p->voices[1] : NULL);
    psg_wave(s, m, &f->voices[2], p ? &p->voices[2] : NULL);
    psg_noise(s, m, &f->drum);
}

static void gb_init_regs(midi_stream_t* s){ psg_init_regs(s, &gb_map); }
static void gb_frame(midi_stream_t* s, const midi_frame_t* f, const midi_frame_t* p){ psg_frame(s, &gb_map, f, p); }

/* --- GBA DMA sound: software mixed wavetable voices ---------------------- */

/* the mixer is in codegen/midi/gba.s; soft voice k is driven by the stream
 * registers GBA_PLAYER_VOICE(k) + 4..7 (step), + 8 (volume), + 9 (wave) */
#define GBA_SOFT_VOICES  4
#define GBA_PSG_VOICES   3

static void gba_soft_voice(midi_stream_t* s, int k, const midi_voice_t* v){
    u8 base = GBA_PLAYER_VOICE(k);
    if(!v->on){
        midi_stream_update(s, base + 8, 0);
        return;
    }
    u32 step = (u32)(v->freq / GBA_PLAYER_RATE * 4294967296.0);
    for(int i = 0; i < 4; i++)
        midi_stream_update(s, base + 4 + i, (step >> (8 * i)) & 0xFF);
    if(v->trigger)
        midi_stream_update(s, base + 9, midi_wave_for_program(v->program));
    // 2 voices per buffer, sample * vol >> 7 must fit in 8 bits: vol <= 64
    midi_stream_update(s, base + 8, midi_clampi(midi_roundf(v->vol * 48.0f), 1, 64));
}

static void gba_init_regs(midi_stream_t* s){
    psg_init_regs(s, &gba_map);
    for(int k = 0; k < GBA_SOFT_VOICES; k++)
        midi_stream_write(s, GBA_PLAYER_VOICE(k) + 8, 0);
}

static void gba_frame(midi_stream_t* s, const midi_frame_t* f, const midi_frame_t* p){
    psg_frame(s, &gba_map, f, p);
    for(int k = 0; k < GBA_SOFT_VOICES; k++)
        gba_soft_voice(s, k, &f->voices[GBA_PSG_VOICES + k]);
}

/* --- GB rom -------------------------------------------------------------- */

#define GB_BANK_SIZE 0x4000
#define GB_MAX_BANKS 256

static bool gb_build(const midi_stream_t* s, const midi_score_t* score, archive_t* out){
    splash_t sp;
    if(!midi_splash_tiles(&sp, GBC_WIDTH, GBC_HEIGHT, score->title, 256))
        return false;

    size_t data_len;
    u8* data = midi_stream_data(s, (GB_MAX_BANKS - 1) * GB_BANK_SIZE, &data_len);
    size_t rom_size = (size_t)midi_rom_banks(data_len, GB_BANK_SIZE, 1, 2) * GB_BANK_SIZE;
    u8* rom = calloc(rom_size, 1);

    // bank 0: player (codegen/midi/gb.s) and splash, the stream from bank 1
    memcpy(rom, assets_midi_gb_bin, sizeof(assets_midi_gb_bin));
    for(int t = 0; t < sp.n_tiles; t++)                  // 2bpp, both planes set
        for(int r = 0; r < 8; r++)
            rom[GB_PLAYER_TILES + t * 16 + r * 2] = rom[GB_PLAYER_TILES + t * 16 + r * 2 + 1] = sp.tiles[t][r];
    for(int y = 0; y < 32; y++)
        for(int x = 0; x < 32; x++)
            rom[GB_PLAYER_MAP + y * 32 + x] = (x < sp.cols && y < sp.rows) ? (u8)sp.map[y * sp.cols + x] : 0;
    splash_free(&sp);
    memcpy(rom + GB_BANK_SIZE, data, data_len);

    // header: Nintendo logo, title, MBC5 without ram, DMG, checksums
    memcpy(rom + 0x104, gb_nintendo_logo, 48);
    memcpy(rom + 0x134, "OBENTOU MIDI", 12);
    rom[0x147] = 0x19;
    while(((size_t)32768 << rom[0x148]) < rom_size)
        rom[0x148]++;
    rom[0x14A] = 0x01;
    u8 hcs = 0;
    for(int i = 0x134; i <= 0x14C; i++)
        hcs = hcs - rom[i] - 1;
    rom[0x14D] = hcs;
    u16 gcs = 0;
    for(size_t i = 0; i < rom_size; i++)
        if(i != 0x14E && i != 0x14F)
            gcs += rom[i];
    rom[0x14E] = gcs >> 8;
    rom[0x14F] = gcs & 0xFF;

    midi_add_rom(out, score->title, "gb", rom, rom_size);
    free(data);
    free(rom);
    return true;
}

/* --- GBA rom ------------------------------------------------------------- */

#define GBA_MAX_ROM  (32 << 20)

static bool gba_build(const midi_stream_t* s, const midi_score_t* score, archive_t* out){
    u8* rom = calloc(GBA_MAX_ROM, 1);
    memcpy(rom, assets_midi_gba_bin, sizeof(assets_midi_gba_bin));     // codegen/midi/gba.s

    for(int w = 0; w < MIDI_N_WAVES; w++)                // the shared waves, signed 8 bit
        for(int i = 0; i < 32; i++)
            rom[GBA_PLAYER_WAVES + w * 32 + i] = (u8)(i8)midi_roundf(midi_wave(w, i) * 127.0f);

    splash_t sp;                                         // mode 3 bitmap, BGR555
    splash_create(&sp, GBA_WIDTH, GBA_HEIGHT, score->title);
    for(int i = 0; i < GBA_WIDTH * GBA_HEIGHT; i++){
        u16 c = sp.pixels[i] ? 0x0000 : 0x7FFF;
        rom[GBA_PLAYER_BITMAP + i * 2] = c & 0xFF;
        rom[GBA_PLAYER_BITMAP + i * 2 + 1] = c >> 8;
    }
    splash_free(&sp);

    size_t data_len = midi_fit_stream(s, GBA_MAX_ROM - GBA_PLAYER_STREAM, rom + GBA_PLAYER_STREAM);
    size_t rom_size = (GBA_PLAYER_STREAM + data_len + 0xFFFF) & ~(size_t)0xFFFF;

    memcpy(rom + 0xA0, "OBENTOU MIDI", 12);              // title
    memcpy(rom + 0xAC, "OBMP00", 6);                     // game and maker code
    rom[0xB2] = 0x96;
    u8 chk = 0;
    for(int i = 0xA0; i <= 0xBC; i++)
        chk -= rom[i];
    rom[0xBD] = chk - 0x19;

    midi_add_rom(out, score->title, "gba", rom, rom_size);
    free(rom);
    return true;
}

const midi_backend_t midi_backend_gb = {
    .core = "GBC",
    .description = "Game Boy: 2 pulse + wave + noise",
    .cfg = {
        .n_voices = 3,
        .has_drums = true,
        .min_freq = 65.0f,
        .max_freq = 4000.0f,
        .fps = GBC_FPS,
        .has_bass_voice = true,
        .bass_voice = 2,
    },
    .init_regs = gb_init_regs,
    .frame = gb_frame,
    .build = gb_build,
};

const midi_backend_t midi_backend_gba = {
    .core = "GBA",
    .description = "Game Boy Advance: 2 pulse + wave + noise + 4 wavetable voices on DMA sound",
    .cfg = {
        .n_voices = GBA_PSG_VOICES + GBA_SOFT_VOICES,
        .has_drums = true,
        .min_freq = 65.0f,
        .max_freq = 4000.0f,
        .fps = GBA_FPS,
        .has_bass_voice = true,
        .bass_voice = 2,
    },
    .init_regs = gba_init_regs,
    .frame = gba_frame,
    .build = gba_build,
};
