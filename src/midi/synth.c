#include "midi/midi_internal.h"

#include <math.h>
#include <stdlib.h>

/*
 * Sound material shared by the backends:
 * - single cycle waveforms (32 steps) for the wavetable chips, chosen from
 *   the GM program;
 * - synthesized drum samples for the chips that can play PCM (NES DMC,
 *   Watara audio DMA): float samples in [-1, 1], ending in silence.
 */

#include <string.h>

float midi_wave(midi_wave_t w, int i){
    float ph = (i & 31) / 32.0f * 2.0f * 3.14159265f;
    switch(w){
        case MIDI_WAVE_SINE:     return sinf(ph);
        case MIDI_WAVE_SQUARE:   return (i < 16 ? 96 : -96) / 127.0f;
        case MIDI_WAVE_SAW:      return (i * 8 - 124) / 127.0f;
        case MIDI_WAVE_TRIANGLE: return (i < 16 ? i * 16 - 120 : (31 - i) * 16 - 120) / 127.0f;
        case MIDI_WAVE_ORGAN:    return sinf(ph) * 0.7f + sinf(ph * 2.0f) * 0.3f;
        case MIDI_WAVE_PULSE25:  return (i < 8 ? 96 : -32) / 127.0f;
        case MIDI_WAVE_PULSE12:  return (i < 4 ? 112 : -16) / 127.0f;
        default:                 return (i < 16 ? 64 : -64) / 127.0f;   // soft square
    }
}

int midi_wave_level(midi_wave_t w, int i, int max){
    return midi_clampi(midi_roundf((midi_wave(w, i) + 1.0f) * 0.5f * max), 0, max);
}

midi_wave_t midi_wave_for_program(int p){
    if(p <= 7)  return MIDI_WAVE_ORGAN;             // piano
    if(p <= 15) return MIDI_WAVE_SINE;              // chromatic percussion
    if(p <= 23) return MIDI_WAVE_ORGAN;             // organ
    if(p >= 32 && p <= 39) return MIDI_WAVE_TRIANGLE; // bass
    if(p <= 55) return MIDI_WAVE_SAW;               // guitar, strings
    if(p <= 71) return MIDI_WAVE_PULSE25;           // brass, reed
    if(p <= 79) return MIDI_WAVE_SINE;              // pipe
    if(p == 80) return MIDI_WAVE_SQUARE;
    if(p <= 87) return MIDI_WAVE_PULSE12;           // lead
    return MIDI_WAVE_SOFT;
}

int midi_drum_index(midi_drum_kind_t kind){
    return kind == MIDI_DRUM_KICK ? 0 : (kind == MIDI_DRUM_SNARE ? 1 : 2);
}

const midi_drum_bank_t* midi_drum_bank(midi_drum_bank_t* bank, float rate, midi_pcm_encoder_t encode, size_t align){
    if(bank->ready)
        return bank;
    static const midi_drum_kind_t kinds[3] = { MIDI_DRUM_KICK, MIDI_DRUM_SNARE, MIDI_DRUM_TOM };
    int max = (int)rate;   // up to one second
    float* pcm = malloc(max * sizeof(float));
    size_t pos = 0;
    for(int k = 0; k < 3; k++){
        int n = midi_drum_synth(kinds[k], rate, pcm, max);
        size_t len = encode(pcm, n, bank->data + pos, sizeof(bank->data) - pos);
        bank->offset[k] = pos;
        bank->len[k] = len;
        pos += (len + align - 1) / align * align;
    }
    free(pcm);
    bank->size = pos;
    bank->ready = true;
    return bank;
}

static float noise(u32* seed){
    *seed = *seed * 1664525u + 1013904223u;
    return ((*seed >> 9) & 0xFFFF) / 32768.0f - 1.0f;
}

int midi_drum_synth(midi_drum_kind_t kind, float rate, float* out, int max_samples){
    float duration, f0, f1, tone, decay;
    switch(kind){
        case MIDI_DRUM_KICK:  duration = 0.16f; f0 = 160.0f; f1 = 45.0f;  tone = 1.0f;  decay = 22.0f; break;
        case MIDI_DRUM_SNARE: duration = 0.14f; f0 = 220.0f; f1 = 160.0f; tone = 0.35f; decay = 28.0f; break;
        case MIDI_DRUM_TOM:   duration = 0.20f; f0 = 240.0f; f1 = 110.0f; tone = 1.0f;  decay = 18.0f; break;
        default:              return 0;
    }

    int n = (int)(duration * rate);
    if(n > max_samples)
        n = max_samples;

    u32 seed = 0x1234567u + (u32)kind;
    float phase = 0.0f;
    for(int i = 0; i < n; i++){
        float t = i / rate;
        float x = t / duration;
        // exponential pitch sweep from f0 to f1
        float f = f1 + (f0 - f1) * expf(-x * 6.0f);
        phase += 2.0f * 3.14159265f * f / rate;
        float env = expf(-t * decay);
        // short attack and a linear fade at the end, to start and end in silence
        if(t < 0.002f) env *= t / 0.002f;
        env *= 1.0f - x;
        float s = tone * sinf(phase) + (1.0f - tone) * noise(&seed);
        out[i] = s * env;
    }
    return n;
}
