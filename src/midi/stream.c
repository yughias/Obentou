#include "midi/midi_internal.h"

#include <string.h>

void midi_stream_init(midi_stream_t* s){
    byte_vec_init(&s->data);
    s->last_frame = 0;
    s->cur_frame = 0;
    for(int i = 0; i < 256; i++)
        s->shadow[i] = -1;
    for(int i = 0; i < 64; i++)
        s->aux[i] = -1;
}

void midi_stream_free(midi_stream_t* s){
    byte_vec_free(&s->data);
}

void midi_stream_set_frame(midi_stream_t* s, int frame){
    s->cur_frame = frame;
}

static void flush_wait(midi_stream_t* s, int frame){
    int wait = frame - s->last_frame;
    while(wait > 0){
        int n = wait > 255 ? 255 : wait;
        byte_vec_push(&s->data, MIDI_CMD_WAIT);
        byte_vec_push(&s->data, (u8)n);
        wait -= n;
    }
    s->last_frame = frame;
}

void midi_stream_write(midi_stream_t* s, u8 reg, u8 value){
    if(reg > MIDI_REG_MAX){
        printf("MIDI: invalid stream register %02X\n", reg);
        return;
    }
    flush_wait(s, s->cur_frame);
    byte_vec_push(&s->data, reg);
    byte_vec_push(&s->data, value);
    s->shadow[reg] = value;
}

void midi_stream_update(midi_stream_t* s, u8 reg, u8 value){
    if(s->shadow[reg] != value)
        midi_stream_write(s, reg, value);
}

void midi_stream_end(midi_stream_t* s, int total_frames){
    flush_wait(s, total_frames);
    byte_vec_push(&s->data, MIDI_CMD_END);
}

size_t midi_fit_stream(const midi_stream_t* s, size_t capacity, u8* out){
    if(s->data.size <= capacity){
        memcpy(out, s->data.data, s->data.size);
        return s->data.size;
    }

    printf("MIDI: song too long for this system, truncated (%zu of %zu bytes)\n", capacity, s->data.size);

    // every command except END is 2 bytes long
    size_t len = (capacity - 1) & ~(size_t)1;
    memcpy(out, s->data.data, len);
    out[len++] = MIDI_CMD_END;
    return len;
}
