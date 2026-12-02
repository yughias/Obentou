#include "midi/midi_internal.h"
#include "midi/players.h"
#include "midi/sms.bin.h"
#include "midi/coleco.bin.h"

#include "cores/tms80/tms80_interface.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

/*
 * Sega Master System and ColecoVision backends: Z80 + SN76489.
 *   voices 0..2 -> tone 0..2, drums -> noise
 * Stream registers are the I/O port of the SN76489 (every write goes to the
 * same port, the latch/data protocol is handled here).
 *
 * SMS:     Sega mapper, player in bank 0, stream from bank 2 in slot 2,
 *          splash in mode 4.
 * Coleco:  32 KiB cartridge at $8000 (the bios is required), the stream
 *          follows the player, splash in graphics mode I.
 */

#define SN_CLOCK 3579545.0f

#define SMS_PSG_PORT    0x7F
#define COLECO_PSG_PORT 0xF0
#define VDP_DATA 0xBE
#define VDP_CTRL 0xBF

#define SMS_BANK_SIZE  0x4000
#define SMS_FIRST_DATA_BANK 2
#define SMS_MAX_BANKS  64
#define SMS_RAM_BANK   0xC000

#define COLECO_MAX_SIZE 0x8000

/* --- SN76489 ------------------------------------------------------------ */

static void sn_write(midi_stream_t* s, u8 port, int key, u8 byte){
    if(s->aux[key] != byte){
        midi_stream_write(s, port, byte);
        s->aux[key] = byte;
    }
}

static int sn_attenuation(float vol){
    if(vol <= 0.0f)
        return 15;
    int att = midi_roundf(-20.0f * log10f(vol) / 2.0f);
    return midi_clampi(att, 0, 14);
}

static void sn_init(midi_stream_t* s, u8 port){
    for(int ch = 0; ch < 4; ch++)
        sn_write(s, port, 8 + ch, 0x90 | (ch << 5) | 0x0F);
}

static void sn_tone(midi_stream_t* s, u8 port, int ch, const midi_voice_t* v){
    if(!v->on){
        sn_write(s, port, 8 + ch, 0x90 | (ch << 5) | 0x0F);
        return;
    }

    int n = midi_clampi(midi_roundf(SN_CLOCK / (32.0f * v->freq)), 1, 1023);
    u8 latch = 0x80 | (ch << 5) | (n & 0x0F);
    u8 data = (n >> 4) & 0x3F;
    if(s->aux[2 * ch] != latch || s->aux[2 * ch + 1] != data){
        // the data byte goes to the last latched register: always latch
        midi_stream_write(s, port, latch);
        s->aux[2 * ch] = latch;
        if(s->aux[2 * ch + 1] != data){
            midi_stream_write(s, port, data);
            s->aux[2 * ch + 1] = data;
        }
    }
    sn_write(s, port, 8 + ch, 0x90 | (ch << 5) | sn_attenuation(v->vol));
}

static void sn_noise(midi_stream_t* s, u8 port, const midi_drum_t* d){
    if(!d->on){
        sn_write(s, port, 11, 0xFF);
        return;
    }
    if(d->trigger){
        u8 rate;
        switch(d->kind){
            case MIDI_DRUM_KICK:
            case MIDI_DRUM_TOM:   rate = 2; break;
            case MIDI_DRUM_SNARE: rate = 1; break;
            default:              rate = 0; break;
        }
        // writing the noise control resets the shift register: always write
        midi_stream_write(s, port, 0xE4 | rate);
        s->aux[6] = 0xE4 | rate;
    }
    sn_write(s, port, 11, 0xF0 | sn_attenuation(d->vol));
}

static void sn_frame(midi_stream_t* s, u8 port, const midi_frame_t* f){
    for(int ch = 0; ch < 3; ch++)
        sn_tone(s, port, ch, &f->voices[ch]);
    sn_noise(s, port, &f->drum);
}

static void sms_init_regs(midi_stream_t* s){ sn_init(s, SMS_PSG_PORT); }
static void sms_frame(midi_stream_t* s, const midi_frame_t* f, const midi_frame_t* p){ (void)p; sn_frame(s, SMS_PSG_PORT, f); }
static void coleco_init_regs(midi_stream_t* s){ sn_init(s, COLECO_PSG_PORT); }
static void coleco_frame(midi_stream_t* s, const midi_frame_t* f, const midi_frame_t* p){ (void)p; sn_frame(s, COLECO_PSG_PORT, f); }

/* --- SMS rom ------------------------------------------------------------ */

static bool sms_build(const midi_stream_t* s, const midi_score_t* score, archive_t* out){
    splash_t sp;
    if(!midi_splash_tiles(&sp, TMS80_WIDTH, TMS80_HEIGHT, score->title, SMS_PLAYER_MAX_TILES))
        return false;

    size_t data_len;
    u8* data = midi_stream_data(s, (SMS_MAX_BANKS - SMS_FIRST_DATA_BANK) * SMS_BANK_SIZE, &data_len);
    size_t rom_size = (size_t)midi_rom_banks(data_len, SMS_BANK_SIZE, SMS_FIRST_DATA_BANK, 4) * SMS_BANK_SIZE;
    u8* rom = malloc(rom_size);
    memset(rom, 0xFF, rom_size);

    // player (codegen/midi/sms.s), splash in mode 4: 4bpp tiles (plane 0), word map
    memcpy(rom, assets_midi_sms_bin, sizeof(assets_midi_sms_bin));
    memset(rom + SMS_PLAYER_TILES, 0, SMS_PLAYER_MAX_TILES * 32);
    for(int t = 0; t < sp.n_tiles; t++)
        for(int r = 0; r < 8; r++)
            rom[SMS_PLAYER_TILES + t * 32 + r * 4] = sp.tiles[t][r];
    for(int i = 0; i < 32 * 24; i++){
        rom[SMS_PLAYER_MAP + i * 2] = sp.map[i] & 0xFF;
        rom[SMS_PLAYER_MAP + i * 2 + 1] = (sp.map[i] >> 8) & 1;
    }
    splash_free(&sp);
    memcpy(rom + SMS_FIRST_DATA_BANK * SMS_BANK_SIZE, data, data_len);

    // "TMR SEGA" header, checksum of the first 32 KiB
    memset(rom + 0x7FF0, 0, 16);
    memcpy(rom + 0x7FF0, "TMR SEGA", 8);
    u16 sum = 0;
    for(int i = 0; i < 0x7FF0; i++)
        sum += rom[i];
    rom[0x7FFA] = sum & 0xFF;
    rom[0x7FFB] = sum >> 8;
    rom[0x7FFF] = 0x4C;                                  // SMS export, 32 KiB checksum

    midi_add_rom(out, score->title, "sms", rom, rom_size);
    free(data);
    free(rom);
    return true;
}

/* --- ColecoVision rom ----------------------------------------------------- */

static bool coleco_build(const midi_stream_t* s, const midi_score_t* score, archive_t* out){
    splash_t sp;
    if(!midi_splash_tiles(&sp, TMS80_WIDTH, TMS80_HEIGHT, score->title, 256))
        return false;

    // player (codegen/midi/coleco.s), splash in graphics mode I, stream after it
    u8* rom = malloc(COLECO_MAX_SIZE);
    memset(rom, 0xFF, COLECO_MAX_SIZE);
    #define ROM(addr) (rom + (addr) - 0x8000)
    memcpy(rom, assets_midi_coleco_bin, sizeof(assets_midi_coleco_bin));
    memset(ROM(COLECO_PLAYER_TILES), 0, 256 * 8);
    for(int t = 0; t < sp.n_tiles; t++)
        memcpy(ROM(COLECO_PLAYER_TILES) + t * 8, sp.tiles[t], 8);
    for(int i = 0; i < 32 * 24; i++)
        *ROM(COLECO_PLAYER_MAP + i) = (u8)sp.map[i];
    splash_free(&sp);
    size_t stream_off = COLECO_PLAYER_STREAM - 0x8000;
    size_t data_len = midi_fit_stream(s, COLECO_MAX_SIZE - stream_off, rom + stream_off);
    #undef ROM

    size_t rom_size = (stream_off + data_len + 0x1FFF) & ~(size_t)0x1FFF;
    midi_add_rom(out, score->title, "col", rom, rom_size);
    free(rom);
    return true;
}

const midi_backend_t midi_backend_sms = {
    .core = "SEGA",
    .description = "Sega Master System: SN76489 3 tone + noise",
    .cfg = {
        .n_voices = 3,
        .has_drums = true,
        .min_freq = 110.0f,
        .max_freq = 4000.0f,
        .fps = TMS80_FPS,
    },
    .init_regs = sms_init_regs,
    .frame = sms_frame,
    .build = sms_build,
};

const midi_backend_t midi_backend_coleco = {
    .core = "COLECO",
    .description = "ColecoVision (bios required): SN76489 3 tone + noise",
    .needs_bios = true,
    .cfg = {
        .n_voices = 3,
        .has_drums = true,
        .min_freq = 110.0f,
        .max_freq = 4000.0f,
        .fps = TMS80_FPS,
    },
    .init_regs = coleco_init_regs,
    .frame = coleco_frame,
    .build = coleco_build,
};
