#include "midi/midi.h"
#include "midi/midi_internal.h"
#include "core.h"
#include "types.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/*
 * MIDI player tests: the parser/allocator on a generated song and, for every
 * supported core, that the generated rom is recognized by the core.
 */

static int failures = 0;

#define CHECK(cond, ...) do { \
    if(!(cond)){ \
        printf("FAIL %s:%d: ", __FILE__, __LINE__); \
        printf(__VA_ARGS__); \
        printf("\n"); \
        failures++; \
    } \
} while(0)

typedef struct { u8 data[4096]; size_t size; } buf_t;

static void put(buf_t* b, const u8* d, size_t n){ memcpy(b->data + b->size, d, n); b->size += n; }
static void put8(buf_t* b, u8 v){ put(b, &v, 1); }
static void put_vlq(buf_t* b, u32 v){
    u8 tmp[4];
    int n = 0;
    tmp[n++] = v & 0x7F;
    while(v >>= 7)
        tmp[n++] = 0x80 | (v & 0x7F);
    while(n--)
        put8(b, tmp[n]);
}
static void event(buf_t* b, u32 delta, u8 status, u8 d1, u8 d2, int len){
    put_vlq(b, delta);
    put8(b, status);
    put8(b, d1);
    if(len > 2)
        put8(b, d2);
}

/* format 0, 96 ticks per quarter at 120 bpm: 1 tick = 1/192 s */
static size_t build_test_midi(u8* out){
    buf_t trk = {0};
    // tempo 500000 us
    const u8 tempo[] = {0x00, 0xFF, 0x51, 0x03, 0x07, 0xA1, 0x20};
    put(&trk, tempo, sizeof(tempo));
    event(&trk, 0, 0xC0, 80, 0, 2);          // ch0 square lead
    event(&trk, 0, 0xC1, 48, 0, 2);          // ch1 strings
    // a chord of 4 notes + a melody note: more notes than voices
    event(&trk, 0, 0x91, 60, 90, 3);
    event(&trk, 0, 0x91, 64, 90, 3);
    event(&trk, 0, 0x91, 67, 90, 3);
    event(&trk, 0, 0x91, 48, 90, 3);
    event(&trk, 0, 0x90, 69, 110, 3);        // A4 on the melody channel
    event(&trk, 0, 0x99, 36, 120, 3);        // kick
    event(&trk, 0, 0x99, 42, 100, 3);        // closed hi-hat, same time
    event(&trk, 96, 0x80, 69, 0, 3);
    event(&trk, 0, 0x90, 72, 110, 3);
    event(&trk, 0, 0x99, 38, 120, 3);        // snare
    event(&trk, 48, 0xE0, 0x00, 0x60, 3);    // pitch bend up
    event(&trk, 48, 0x80, 72, 0, 3);
    event(&trk, 0, 0x81, 60, 0, 3);
    event(&trk, 0, 0x81, 64, 0, 3);
    event(&trk, 0, 0x81, 67, 0, 3);
    event(&trk, 0, 0x81, 48, 0, 3);
    const u8 eot[] = {0x00, 0xFF, 0x2F, 0x00};
    put(&trk, eot, sizeof(eot));

    buf_t b = {0};
    const u8 hdr[] = {'M','T','h','d', 0,0,0,6, 0,0, 0,1, 0,96, 'M','T','r','k'};
    put(&b, hdr, sizeof(hdr));
    put8(&b, (trk.size >> 24) & 0xFF);
    put8(&b, (trk.size >> 16) & 0xFF);
    put8(&b, (trk.size >> 8) & 0xFF);
    put8(&b, trk.size & 0xFF);
    put(&b, trk.data, trk.size);
    memcpy(out, b.data, b.size);
    return b.size;
}

static void test_score(const u8* midi, size_t size){
    CHECK(fabsf(midi_key_to_freq(69) - 440.0f) < 0.01f, "A4 is not 440 Hz");
    CHECK(fabsf(midi_key_to_freq(81) - 880.0f) < 0.01f, "A5 is not 880 Hz");

    midi_alloc_cfg_t cfg = { .n_voices = 3, .has_drums = true, .min_freq = 100.0f, .max_freq = 2000.0f, .fps = 60.0f };
    midi_score_t score;
    CHECK(midi_score_build(&score, midi, size, &cfg), "score build failed");
    if(!score.frames)
        return;

    // 1 second of music + tail
    CHECK(score.n_frames >= 60 && score.n_frames <= 120, "unexpected length %d", score.n_frames);

    const midi_frame_t* f0 = &score.frames[0];
    int on = 0;
    bool melody = false;
    for(int v = 0; v < MIDI_MAX_VOICES; v++){
        if(!f0->voices[v].on)
            continue;
        on++;
        CHECK(f0->voices[v].trigger, "voice %d not triggered on the first frame", v);
        CHECK(f0->voices[v].freq >= cfg.min_freq && f0->voices[v].freq <= cfg.max_freq, "frequency out of range");
        if(f0->voices[v].key == 69)
            melody = true;
    }
    CHECK(on == 3, "expected 3 voices on, got %d", on);
    CHECK(melody, "the highest note must not be dropped");
    CHECK(f0->drum.trigger && f0->drum.kind == MIDI_DRUM_KICK, "kick not triggered");
    CHECK(!f0->drum_hi.on, "second drum lane used without split_drums");

    // octave shift of the low C3 (130.8 Hz is in range, C2 would not be)
    for(int v = 0; v < 3; v++)
        if(f0->voices[v].on && f0->voices[v].key == 48)
            CHECK(fabsf(f0->voices[v].freq - 130.81f) < 0.1f, "C3 wrong freq %f", f0->voices[v].freq);

    // at 0.5 s the melody changes to C5 and the snare is hit
    const midi_frame_t* f30 = &score.frames[30];
    bool c5 = false;
    for(int v = 0; v < 3; v++)
        if(f30->voices[v].on && f30->voices[v].key == 72 && f30->voices[v].trigger)
            c5 = true;
    CHECK(c5, "C5 not triggered at frame 30");
    CHECK(f30->drum.trigger && f30->drum.kind == MIDI_DRUM_SNARE, "snare not triggered");

    // pitch bend at 0.75 s raises the melody
    const midi_frame_t* f50 = &score.frames[50];
    for(int v = 0; v < 3; v++)
        if(f50->voices[v].on && f50->voices[v].key == 72)
            CHECK(f50->voices[v].freq > midi_key_to_freq(72) * 1.02f, "pitch bend not applied");

    // everything is released at the end
    const midi_frame_t* last = &score.frames[score.n_frames - 1];
    for(int v = 0; v < MIDI_MAX_VOICES; v++)
        CHECK(!last->voices[v].on, "voice %d still on at the end", v);

    midi_score_free(&score);

    // two drum lanes: kick and hi-hat at the same time
    cfg.split_drums = true;
    CHECK(midi_score_build(&score, midi, size, &cfg), "score build failed");
    if(score.frames){
        f0 = &score.frames[0];
        CHECK(f0->drum.trigger && f0->drum.kind == MIDI_DRUM_KICK, "split: kick not on the first lane");
        CHECK(f0->drum_hi.trigger && f0->drum_hi.kind == MIDI_DRUM_HIHAT_CLOSED, "split: hi-hat not on the second lane");
        midi_score_free(&score);
    }
}

static void test_stream(){
    midi_stream_t s;
    midi_stream_init(&s);
    midi_stream_set_frame(&s, 0);
    midi_stream_write(&s, 0x10, 0x01);
    midi_stream_update(&s, 0x10, 0x01);       // unchanged: not emitted
    midi_stream_set_frame(&s, 300);
    midi_stream_update(&s, 0x10, 0x02);
    midi_stream_end(&s, 301);
    const u8 expected[] = {0x10, 0x01, 0xFE, 0xFF, 0xFE, 45, 0x10, 0x02, 0xFE, 0x01, 0xFF};
    CHECK(s.data.size == sizeof(expected) && !memcmp(s.data.data, expected, sizeof(expected)), "unexpected stream encoding");

    u8 small[8];
    size_t len = midi_fit_stream(&s, sizeof(small), small);
    CHECK(len <= sizeof(small) && small[len - 1] == MIDI_CMD_END, "truncated stream not terminated");
    midi_stream_free(&s);
}

static void test_cores(const char* midi_path){
    const char* names[] = {"GBC", "GBA", "NES", "SEGA", "COLECO", "PCE", "SPECCY", "GAMATE", "WATARA", "PV1000", "PACMAN"};
    for(size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++){
        CHECK(midi_core_supported(names[i]), "%s not supported", names[i]);
        archive_t* archive = midi_build_archive(midi_path, names[i]);
        CHECK(archive != NULL, "%s: build failed", names[i]);
        if(!archive)
            continue;

        const core_t* core = NULL;
        for(size_t c = 0; c < n_cores; c++)
            if(!strcmp(cores[c].name, names[i]))
                core = &cores[c];
        CHECK(core && core->detect(archive, NULL), "%s: rom not detected by the core", names[i]);
        archive_free(archive);
    }

    CHECK(!midi_build_archive(midi_path, "SPACEINVADERS"), "unsupported core accepted");
    CHECK(!midi_build_archive(midi_path, NULL), "missing core accepted");
    CHECK(midi_core_needs_bios("COLECO") && !midi_core_needs_bios("GBC"), "wrong bios requirement");
}

int main(){
    u8 midi[4096];
    size_t size = build_test_midi(midi);

    const char* path = "test_midi_song.mid";
    FILE* f = fopen(path, "wb");
    fwrite(midi, 1, size, f);
    fclose(f);

    test_score(midi, size);
    test_stream();
    test_cores(path);

    const char* bad = "test_midi_bad.mid";
    f = fopen(bad, "wb");
    fwrite("not a midi", 1, 10, f);
    fclose(f);
    CHECK(!midi_build_archive(bad, "GBC"), "invalid midi accepted");

    remove(path);
    remove(bad);

    if(failures){
        printf("\nMIDI tests: %d failure(s)\n", failures);
        return EXIT_FAILURE;
    }
    printf("\nMIDI tests: all passed\n");
    return EXIT_SUCCESS;
}
