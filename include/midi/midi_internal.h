#ifndef __MIDI_INTERNAL_H__
#define __MIDI_INTERNAL_H__

#include "types.h"
#include "utils/archive.h"
#include "utils/serializer.h"

/* ------------------------------------------------------------------------ */
/* score: MIDI file converted in per-frame voice states                     */
/* ------------------------------------------------------------------------ */

#define MIDI_MAX_VOICES 8

typedef struct midi_voice_t {
    bool on;          /* a note is sounding on this voice */
    bool trigger;     /* a new note started on this frame */
    float freq;       /* frequency in Hz (pitch bend applied) */
    float vol;        /* 0..1: velocity * channel volume * soft envelope */
    float base_vol;   /* 0..1: velocity * channel volume (no envelope) */
    int key;          /* midi key */
    int program;      /* GM program of the midi channel */
    int channel;      /* midi channel */
    bool percussive;  /* the instrument decays naturally (piano, guitar...) */
} midi_voice_t;

typedef enum midi_drum_kind_t {
    MIDI_DRUM_NONE,
    MIDI_DRUM_KICK,
    MIDI_DRUM_SNARE,
    MIDI_DRUM_HIHAT_CLOSED,
    MIDI_DRUM_HIHAT_OPEN,
    MIDI_DRUM_TOM,
    MIDI_DRUM_CYMBAL,
} midi_drum_kind_t;

typedef struct midi_drum_t {
    bool on;               /* drum still audible (soft envelope > 0) */
    bool trigger;          /* a drum hit started on this frame */
    midi_drum_kind_t kind;
    int key;
    float vol;             /* 0..1 with soft decay */
    float base_vol;        /* 0..1 velocity of the hit */
    int age;               /* frames since the hit */
} midi_drum_t;

typedef struct midi_frame_t {
    midi_voice_t voices[MIDI_MAX_VOICES];
    midi_drum_t drum;      /* every drum, or kick/snare/tom with split_drums */
    midi_drum_t drum_hi;   /* hi-hat/cymbal with split_drums */
} midi_frame_t;

typedef struct midi_score_t {
    char title[64];
    float fps;
    int n_voices;
    int n_frames;
    midi_frame_t* frames;
} midi_score_t;

/* configuration of the allocator, filled by the backend */
typedef struct midi_alloc_cfg_t {
    int n_voices;       /* melodic voices available on the chip */
    bool has_drums;     /* the chip can play drums (noise channel) */
    bool split_drums;   /* two drum lanes: kick/snare/tom + hi-hat/cymbal */
    float min_freq;     /* notes outside the range are octave shifted */
    float max_freq;
    float fps;          /* frame rate of the core */
    bool has_bass_voice;/* bass_voice is preferred for the lowest note */
    int bass_voice;
} midi_alloc_cfg_t;

bool midi_score_build(midi_score_t* score, const u8* midi_data, size_t midi_size, const midi_alloc_cfg_t* cfg);
void midi_score_free(midi_score_t* score);
float midi_key_to_freq(float key);

/* ------------------------------------------------------------------------ */
/* register stream                                                          */
/* ------------------------------------------------------------------------ */

/*
 * Common stream format interpreted by all the players:
 *   0x00..0xFC  reg, value : write value to register 'reg' (meaning of reg
 *                            is backend specific, usually an index into a
 *                            table of the player or the low byte of an
 *                            I/O address)
 *   0xFE n                 : wait n frames (n = 1..255)
 *   0xFF                   : end of song, restart from the beginning
 */
#define MIDI_CMD_WAIT 0xFE
#define MIDI_CMD_END  0xFF
#define MIDI_REG_MAX  0xFC

typedef struct midi_stream_t {
    byte_vec_t data;
    int last_frame;          /* frame of the last emitted write */
    int cur_frame;           /* frame currently being generated */
    int shadow[256];         /* last value written to each reg (-1 unknown) */
    int aux[64];             /* backend private state (e.g. latched chips) */
} midi_stream_t;

void midi_stream_init(midi_stream_t* s);
void midi_stream_free(midi_stream_t* s);
void midi_stream_set_frame(midi_stream_t* s, int frame);
/* always emits the write */
void midi_stream_write(midi_stream_t* s, u8 reg, u8 value);
/* emits the write only if the value is different from the last one */
void midi_stream_update(midi_stream_t* s, u8 reg, u8 value);
/* closes the stream: waits until total_frames and appends END */
void midi_stream_end(midi_stream_t* s, int total_frames);

/* ------------------------------------------------------------------------ */
/* splash screen                                                            */
/* ------------------------------------------------------------------------ */

typedef struct splash_t {
    int width, height;   /* in pixels (multiple of 8) */
    u8* pixels;          /* 1 byte per pixel: 0 background, 1 foreground */
    /* tile view, filled by splash_tileize */
    int cols, rows;
    u16* map;            /* cols * rows tile indexes */
    int n_tiles;
    u8 (*tiles)[8];      /* 1bpp tiles, bit 7 = leftmost pixel */
} splash_t;

/* renders "OBENTOU / MIDI PLAYER / <title>" into a width x height canvas */
void splash_create(splash_t* s, int width, int height, const char* title);
/* builds an optimized tileset (tile 0 is always blank) */
void splash_tileize(splash_t* s);
void splash_free(splash_t* s);
static inline u8 splash_pixel(const splash_t* s, int x, int y){
    if(x < 0 || y < 0 || x >= s->width || y >= s->height) return 0;
    return s->pixels[y * s->width + x];
}
/* 8 pixels starting at x = 8 * xb, bit 7 = leftmost */
static inline u8 splash_byte(const splash_t* s, int xb, int y){
    u8 b = 0;
    for(int i = 0; i < 8; i++)
        b |= splash_pixel(s, xb * 8 + i, y) << (7 - i);
    return b;
}

/* ------------------------------------------------------------------------ */
/* backends                                                                 */
/* ------------------------------------------------------------------------ */

typedef struct midi_backend_t {
    const char* core;            /* core name, as in cores[] */
    const char* description;
    bool needs_bios;             /* the rom can't boot without the system bios */
    midi_alloc_cfg_t cfg;
    /* converts the score to the register stream */
    void (*init_regs)(midi_stream_t* s);
    void (*frame)(midi_stream_t* s, const midi_frame_t* frame, const midi_frame_t* prev);
    /* builds the files of the rom; returns false on error */
    bool (*build)(const midi_stream_t* s, const midi_score_t* score, archive_t* out);
} midi_backend_t;

extern const midi_backend_t midi_backend_gb;
extern const midi_backend_t midi_backend_gba;
extern const midi_backend_t midi_backend_nes;
extern const midi_backend_t midi_backend_sms;
extern const midi_backend_t midi_backend_coleco;
extern const midi_backend_t midi_backend_pce;
extern const midi_backend_t midi_backend_speccy;
extern const midi_backend_t midi_backend_gamate;
extern const midi_backend_t midi_backend_watara;
extern const midi_backend_t midi_backend_pv1000;
extern const midi_backend_t midi_backend_pacman;

/* synth.c: single cycle waveforms (32 steps, values in [-1, 1]) */
typedef enum midi_wave_t {
    MIDI_WAVE_SINE, MIDI_WAVE_SQUARE, MIDI_WAVE_SAW, MIDI_WAVE_TRIANGLE,
    MIDI_WAVE_ORGAN, MIDI_WAVE_PULSE25, MIDI_WAVE_PULSE12, MIDI_WAVE_SOFT,
    MIDI_N_WAVES
} midi_wave_t;
float midi_wave(midi_wave_t w, int i);
/* step i of the wave as an unsigned level 0..max */
int midi_wave_level(midi_wave_t w, int i, int max);
midi_wave_t midi_wave_for_program(int program);

/* synthesized kick/snare/tom sample at the given rate (other kinds: 0
 * samples); returns the number of samples written in out */
int midi_drum_synth(midi_drum_kind_t kind, float rate, float* out, int max_samples);

/* kick, snare and tom samples encoded for a chip, built once */
typedef size_t (*midi_pcm_encoder_t)(const float* pcm, int n, u8* out, size_t max);
typedef struct midi_drum_bank_t {
    bool ready;
    u8 data[0x1F00];
    size_t size;
    size_t offset[3], len[3];   /* kick, snare, tom (see midi_drum_index) */
} midi_drum_bank_t;
const midi_drum_bank_t* midi_drum_bank(midi_drum_bank_t* bank, float rate, midi_pcm_encoder_t encode, size_t align);
int midi_drum_index(midi_drum_kind_t kind);

/* AY-3-8910 register writes (stream registers = AY registers) */
void midi_ay_init_regs(midi_stream_t* s);
void midi_ay_frame(midi_stream_t* s, const midi_frame_t* f, float clock);

/* helpers shared by backends */
static inline int midi_clampi(int v, int lo, int hi){ return v < lo ? lo : (v > hi ? hi : v); }
static inline int midi_roundf(float v){ return (int)(v + (v >= 0 ? 0.5f : -0.5f)); }
/* splits a contiguous stream in banks: returns the number of bytes that can
 * be stored given the available space, printing a warning on truncation */
size_t midi_fit_stream(const midi_stream_t* s, size_t capacity, u8* out);

/* rom building helpers (midi.c) */
/* splash_create + splash_tileize, false (and freed) with more than max_tiles */
bool midi_splash_tiles(splash_t* sp, int width, int height, const char* title, int max_tiles);
/* the stream fitted in capacity bytes (malloc'd), its length in len */
u8* midi_stream_data(const midi_stream_t* s, size_t capacity, size_t* len);
/* banks of a rom: fixed_banks + the data, rounded up to a power of 2 */
int midi_rom_banks(size_t data_len, size_t bank_size, int fixed_banks, int min_banks);
/* adds "<title>.<ext>" to the archive */
void midi_add_rom(archive_t* out, const char* title, const char* ext, const u8* data, size_t size);

#endif
