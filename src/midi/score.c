#include "midi/midi_internal.h"

#include "tml.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

/*
 * Converts the MIDI events into per-frame voice states.
 *
 * The allocator keeps a note on the same voice for its whole duration.
 * When all the voices are busy, the oldest note is stolen, except the
 * highest (melody) and the lowest (bass) ones. Stolen or waiting notes can
 * get a voice back as soon as one is free again.
 */

#define MAX_ACTIVE_NOTES 128
#define MAX_SONG_SECONDS (20 * 60)
#define DRUM_CHANNEL 9

typedef struct active_note_t {
    int channel;
    int key;
    int velocity;
    int start_frame;
    int voice;          /* -1 if not assigned */
    int voice_start;    /* frame when the note got its voice */
    bool sustained;     /* released while the sustain pedal was down */
} active_note_t;

typedef struct channel_state_t {
    int program;
    int volume;
    int expression;
    int pitch_bend;     /* 0..16383 */
    int bend_range;     /* semitones */
    bool sustain;
    int rpn_msb, rpn_lsb;
} channel_state_t;

typedef struct alloc_t {
    const midi_alloc_cfg_t* cfg;
    channel_state_t ch[16];
    active_note_t notes[MAX_ACTIVE_NOTES];
    int n_notes;
    int voice_note[MIDI_MAX_VOICES]; /* index in notes or -1 */
    midi_drum_t drums[2];            /* [1] used only with split_drums */
    int drum_decay[2];               /* frames for the drum to fade out */
} alloc_t;

float midi_key_to_freq(float key){
    return 440.0f * powf(2.0f, (key - 69.0f) / 12.0f);
}

static bool is_percussive_program(int p){
    return (p >= 0 && p <= 15) || (p >= 24 && p <= 39) ||
           (p >= 45 && p <= 47) || (p >= 104 && p <= 119);
}

static midi_drum_kind_t drum_kind(int key){
    switch(key){
        case 35: case 36:
        return MIDI_DRUM_KICK;
        case 37: case 38: case 39: case 40:
        return MIDI_DRUM_SNARE;
        case 42: case 44: case 54: case 69: case 70: case 75: case 76: case 77:
        return MIDI_DRUM_HIHAT_CLOSED;
        case 46: case 53: case 56: case 80: case 81:
        return MIDI_DRUM_HIHAT_OPEN;
        case 41: case 43: case 45: case 47: case 48: case 50:
        case 60: case 61: case 62: case 63: case 64: case 65: case 66:
        return MIDI_DRUM_TOM;
        case 49: case 51: case 52: case 55: case 57: case 59:
        return MIDI_DRUM_CYMBAL;
        default:
        return MIDI_DRUM_HIHAT_CLOSED;
    }
}

static int drum_priority(midi_drum_kind_t k){
    switch(k){
        case MIDI_DRUM_KICK: return 6;
        case MIDI_DRUM_SNARE: return 5;
        case MIDI_DRUM_TOM: return 4;
        case MIDI_DRUM_CYMBAL: return 3;
        case MIDI_DRUM_HIHAT_OPEN: return 2;
        case MIDI_DRUM_HIHAT_CLOSED: return 1;
        default: return 0;
    }
}

static float drum_decay_seconds(midi_drum_kind_t k){
    switch(k){
        case MIDI_DRUM_KICK: return 0.12f;
        case MIDI_DRUM_SNARE: return 0.16f;
        case MIDI_DRUM_TOM: return 0.20f;
        case MIDI_DRUM_CYMBAL: return 0.60f;
        case MIDI_DRUM_HIHAT_OPEN: return 0.25f;
        case MIDI_DRUM_HIHAT_CLOSED: return 0.05f;
        default: return 0.1f;
    }
}

static void release_note(alloc_t* a, int idx){
    active_note_t* n = &a->notes[idx];
    if(n->voice >= 0)
        a->voice_note[n->voice] = -1;
    // keep voice_note indexes valid after the removal
    int last = a->n_notes - 1;
    if(idx != last){
        a->notes[idx] = a->notes[last];
        if(a->notes[idx].voice >= 0)
            a->voice_note[a->notes[idx].voice] = idx;
    }
    a->n_notes--;
}

static void note_off(alloc_t* a, int channel, int key){
    for(int i = 0; i < a->n_notes; i++){
        active_note_t* n = &a->notes[i];
        if(n->channel == channel && n->key == key && !n->sustained){
            if(a->ch[channel].sustain)
                n->sustained = true;
            else
                release_note(a, i);
            return;
        }
    }
}

static bool is_high_drum(midi_drum_kind_t k){
    return k == MIDI_DRUM_HIHAT_CLOSED || k == MIDI_DRUM_HIHAT_OPEN || k == MIDI_DRUM_CYMBAL;
}

static void drum_hit(alloc_t* a, int key, int velocity, int frame){
    midi_drum_kind_t kind = drum_kind(key);
    int lane = a->cfg->split_drums && is_high_drum(kind) ? 1 : 0;
    midi_drum_t* d = &a->drums[lane];
    if(d->on){
        bool same_frame = d->trigger && d->age == 0;
        // keep a strong hit when a weaker one arrives immediately after
        if(drum_priority(d->kind) > drum_priority(kind) && (same_frame || d->age < 2))
            return;
    }
    d->on = true;
    d->trigger = true;
    d->kind = kind;
    d->key = key;
    d->base_vol = velocity / 127.0f;
    d->vol = d->base_vol;
    d->age = 0;
    a->drum_decay[lane] = (int)(drum_decay_seconds(kind) * a->cfg->fps) + 1;
    (void)frame;
}

static void note_on(alloc_t* a, int channel, int key, int velocity, int frame){
    if(velocity == 0){
        note_off(a, channel, key);
        return;
    }

    if(channel == DRUM_CHANNEL){
        if(a->cfg->has_drums)
            drum_hit(a, key, velocity, frame);
        return;
    }

    // retrigger of a key still sounding
    for(int i = 0; i < a->n_notes; i++){
        if(a->notes[i].channel == channel && a->notes[i].key == key){
            release_note(a, i);
            break;
        }
    }

    if(a->n_notes == MAX_ACTIVE_NOTES){
        // drop the oldest note
        int oldest = 0;
        for(int i = 1; i < a->n_notes; i++)
            if(a->notes[i].start_frame < a->notes[oldest].start_frame)
                oldest = i;
        release_note(a, oldest);
    }

    active_note_t* n = &a->notes[a->n_notes++];
    n->channel = channel;
    n->key = key;
    n->velocity = velocity;
    n->start_frame = frame;
    n->voice = -1;
    n->voice_start = frame;
    n->sustained = false;
}

static void control_change(alloc_t* a, int channel, int control, int value){
    channel_state_t* c = &a->ch[channel];
    switch(control){
        case TML_VOLUME_MSB: c->volume = value; break;
        case TML_EXPRESSION_MSB: c->expression = value; break;
        case TML_RPN_MSB: c->rpn_msb = value; break;
        case TML_RPN_LSB: c->rpn_lsb = value; break;
        case TML_DATA_ENTRY_MSB:
        if(c->rpn_msb == 0 && c->rpn_lsb == 0)
            c->bend_range = value ? value : 1;
        break;
        case TML_SUSTAIN_SWITCH:
        c->sustain = value >= 64;
        if(!c->sustain){
            for(int i = a->n_notes - 1; i >= 0; i--)
                if(a->notes[i].channel == channel && a->notes[i].sustained)
                    release_note(a, i);
        }
        break;
        case TML_ALL_CTRL_OFF:
        c->expression = 127;
        c->pitch_bend = 8192;
        c->sustain = false;
        break;
        case TML_ALL_SOUND_OFF:
        case TML_ALL_NOTES_OFF:
        for(int i = a->n_notes - 1; i >= 0; i--)
            if(a->notes[i].channel == channel)
                release_note(a, i);
        break;
    }
}

static void assign_voices(alloc_t* a, int frame){
    int n_voices = a->cfg->n_voices;

    // protect the highest and the lowest notes from being stolen
    int highest = -1, lowest = -1;
    for(int i = 0; i < a->n_notes; i++){
        if(highest < 0 || a->notes[i].key > a->notes[highest].key) highest = i;
        if(lowest < 0 || a->notes[i].key < a->notes[lowest].key) lowest = i;
    }

    // waiting notes: melody first, then bass, then the newest ones
    for(;;){
        int best = -1;
        if(highest >= 0 && a->notes[highest].voice < 0)
            best = highest;
        else if(n_voices >= 3 && lowest >= 0 && a->notes[lowest].voice < 0)
            best = lowest;
        if(best < 0){
            for(int i = 0; i < a->n_notes; i++){
                active_note_t* n = &a->notes[i];
                if(n->voice >= 0)
                    continue;
                if(best < 0 || n->start_frame > a->notes[best].start_frame ||
                   (n->start_frame == a->notes[best].start_frame && n->key > a->notes[best].key))
                    best = i;
            }
        }
        if(best < 0)
            break;
        bool protected_note = best == highest || (n_voices >= 3 && best == lowest);

        // the bass voice (e.g. a triangle channel) is reserved to the
        // lowest note, the other notes use it only when nothing else is free
        int voice = -1;
        bool is_bass = best == lowest;
        if(a->cfg->has_bass_voice && is_bass && a->voice_note[a->cfg->bass_voice] < 0)
            voice = a->cfg->bass_voice;
        for(int v = 0; v < n_voices && voice < 0; v++){
            if(a->cfg->has_bass_voice && v == a->cfg->bass_voice)
                continue;
            if(a->voice_note[v] < 0)
                voice = v;
        }
        if(voice < 0 && a->cfg->has_bass_voice && a->voice_note[a->cfg->bass_voice] < 0)
            voice = a->cfg->bass_voice;

        if(voice < 0){
            // steal the oldest unprotected voice, if the new note is newer
            int victim = -1;
            for(int v = 0; v < n_voices; v++){
                int idx = a->voice_note[v];
                if(idx == highest || (n_voices >= 3 && idx == lowest))
                    continue;
                if(victim < 0 || a->notes[idx].start_frame < a->notes[a->voice_note[victim]].start_frame)
                    victim = v;
            }
            if(victim < 0 && best == highest){
                // the new melody note always gets a voice
                for(int v = 0; v < n_voices; v++)
                    if(a->voice_note[v] != lowest || n_voices < 3){
                        victim = v;
                        break;
                    }
            }
            if(victim < 0)
                break;
            active_note_t* old = &a->notes[a->voice_note[victim]];
            if(old->start_frame >= a->notes[best].start_frame && !protected_note)
                break;
            old->voice = -1;
            a->voice_note[victim] = -1;
            voice = victim;
        }

        a->notes[best].voice = voice;
        a->notes[best].voice_start = frame;
        a->voice_note[voice] = best;
    }
}

static void fill_frame(alloc_t* a, midi_frame_t* out, const midi_frame_t* prev, int frame){
    const midi_alloc_cfg_t* cfg = a->cfg;
    memset(out, 0, sizeof(*out));

    for(int v = 0; v < cfg->n_voices; v++){
        int idx = a->voice_note[v];
        midi_voice_t* voice = &out->voices[v];
        if(idx < 0)
            continue;
        active_note_t* n = &a->notes[idx];
        channel_state_t* c = &a->ch[n->channel];

        float bend = (c->pitch_bend - 8192) / 8192.0f * c->bend_range;
        float freq = midi_key_to_freq(n->key + bend);
        if(cfg->min_freq > 0)
            while(freq < cfg->min_freq) freq *= 2.0f;
        if(cfg->max_freq > 0)
            while(freq > cfg->max_freq) freq *= 0.5f;

        voice->on = true;
        voice->freq = freq;
        voice->key = n->key;
        voice->channel = n->channel;
        voice->program = c->program;
        voice->percussive = is_percussive_program(c->program);
        voice->base_vol = (n->velocity / 127.0f) * (c->volume / 127.0f) * (c->expression / 127.0f);

        float env = 1.0f;
        float age = (frame - n->voice_start) / cfg->fps;
        if(voice->percussive)
            env = 0.25f + 0.75f * expf(-age * 1.5f);
        else
            env = 0.8f + 0.2f * expf(-age * 4.0f);
        voice->vol = voice->base_vol * env;

        voice->trigger = n->voice_start == frame ||
                         !prev || !prev->voices[v].on ||
                         prev->voices[v].key != n->key ||
                         prev->voices[v].channel != n->channel;
    }

    for(int lane = 0; lane < 2; lane++){
        midi_drum_t* d = &a->drums[lane];
        if(d->on){
            float t = 1.0f - (float)d->age / a->drum_decay[lane];
            if(t <= 0){
                d->on = false;
            } else {
                d->vol = d->base_vol * t;
            }
        }
        if(lane == 0)
            out->drum = *d;
        else
            out->drum_hi = *d;
        d->trigger = false;
        if(d->on)
            d->age++;
    }
}

bool midi_score_build(midi_score_t* score, const u8* midi_data, size_t midi_size, const midi_alloc_cfg_t* cfg){
    memset(score, 0, sizeof(*score));
    tml_message* first = tml_load_memory(midi_data, (int)midi_size);
    if(!first){
        printf("MIDI: invalid midi file\n");
        return false;
    }

    unsigned int length_ms = 0;
    int total_notes = 0;
    tml_get_info(first, NULL, NULL, &total_notes, NULL, &length_ms);
    if(total_notes == 0){
        printf("MIDI: the file contains no notes\n");
        tml_free(first);
        return false;
    }

    if(length_ms > MAX_SONG_SECONDS * 1000u){
        printf("MIDI: song truncated to %d seconds\n", MAX_SONG_SECONDS);
        length_ms = MAX_SONG_SECONDS * 1000u;
    }

    score->fps = cfg->fps;
    score->n_voices = cfg->n_voices;
    score->n_frames = (int)(length_ms * cfg->fps / 1000.0f) + (int)(cfg->fps / 2) + 1;
    score->frames = calloc(score->n_frames, sizeof(midi_frame_t));
    if(!score->frames){
        tml_free(first);
        return false;
    }

    alloc_t* a = calloc(1, sizeof(alloc_t));
    a->cfg = cfg;
    for(int i = 0; i < 16; i++){
        a->ch[i].volume = 100;
        a->ch[i].expression = 127;
        a->ch[i].pitch_bend = 8192;
        a->ch[i].bend_range = 2;
        a->ch[i].rpn_msb = a->ch[i].rpn_lsb = 127;
    }
    for(int v = 0; v < MIDI_MAX_VOICES; v++)
        a->voice_note[v] = -1;

    tml_message* msg = first;
    for(int f = 0; f < score->n_frames; f++){
        while(msg && (int)(msg->time * cfg->fps / 1000.0f + 0.5f) <= f){
            int ch = msg->channel & 0x0F;
            switch(msg->type){
                case TML_NOTE_ON: note_on(a, ch, msg->key, msg->velocity, f); break;
                case TML_NOTE_OFF: note_off(a, ch, msg->key); break;
                case TML_PROGRAM_CHANGE: a->ch[ch].program = msg->program & 0x7F; break;
                case TML_PITCH_BEND: a->ch[ch].pitch_bend = msg->pitch_bend; break;
                case TML_CONTROL_CHANGE: control_change(a, ch, msg->control, msg->control_value); break;
            }
            msg = msg->next;
        }
        assign_voices(a, f);
        fill_frame(a, &score->frames[f], f ? &score->frames[f - 1] : NULL, f);
    }

    free(a);
    tml_free(first);
    return true;
}

void midi_score_free(midi_score_t* score){
    free(score->frames);
    score->frames = NULL;
    score->n_frames = 0;
}
