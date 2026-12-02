#ifndef __CORES_H__
#define __CORES_H__

#include "SDL3/SDL.h"

#include "types.h"

#include "utils/controls.h"
#include "utils/archive.h"
#include "utils/vec.h"
#include "utils/serializer.h"
#include "utils/sound.h"

typedef void* (*init_ptr)(const archive_t* rom_archive, const archive_t* bios_archive);
typedef void (*run_frame_ptr)(void* ctx);
typedef bool (*detect_ptr)(const archive_t* rom_archive, const archive_t* bios_archive);
typedef void (*save_ptr)(void* ctx, const char* sav_path);
typedef void (*free_ptr)(void* ctx);
typedef byte_vec_t (*savestate_ptr)(void* ctx);
typedef bool (*loadstate_ptr)(void* ctx, byte_vec_t* state);
typedef void (*audio_callback_ptr)(void* userdata, Uint8* stream, int len);

typedef struct sound_channel_t {
    const char* name;
    int min;
    int max;
} sound_channel_t;

#define MAX_WIDGETS 8

typedef struct widget_t {
    const char* name;
    bool (*draw)(void*);
} widget_t;

typedef struct core_t {
    const char name[32];
    detect_ptr detect;
    init_ptr init;
    run_frame_ptr run_frame;
    save_ptr save;
    free_ptr free;
    const int width, height;
    const float fps;
    const float sound_push_rate;
    SDL_AudioSpec audio_spec;
    audio_callback_ptr sound_callback;
    control_t control_begin;
    control_t control_end;
    control_type_t control_type_begin;
    control_type_t control_type_end;
    savestate_ptr savestate;
    loadstate_ptr loadstate;
    bool has_bios;
    sound_channel_t sound_channels[MAX_AUDIO_CHANNELS];
    widget_t widgets[MAX_WIDGETS];
} core_t;

typedef struct core_ctx_t {
    int speed_level;
    bool pause;
    const core_t* core;
    archive_t* rom;
    archive_t* bios;
    void* emu;
} core_ctx_t;

typedef struct ctx_args_t {
    core_ctx_t* ctx;
    int value;
} ctx_args_t;

extern const core_t cores[];
extern const size_t n_cores;

const core_t* core_detect(const archive_t* rom_archive, const archive_t* bios_archive, const char* force_core);
void core_restart(core_ctx_t* ctx);
void core_switch_pause(core_ctx_t* ctx);
bool core_is_paused(core_ctx_t* ctx);
void core_ctx_set_speed(ctx_args_t* ctx);
void core_ctx_close(core_ctx_t* ctx);
void core_save_emu(core_ctx_t* ctx);
void core_ctx_init(core_ctx_t* ctx, const char* rom_path, const char* bios_path, const char* force_core);
/* builds a rom playing midi_path with the sound chip of force_core (see midi/midi.h) */
void core_ctx_init_midi(core_ctx_t* ctx, const char* midi_path, const char* bios_path, const char* force_core, const char* midi_out);
void core_ctx_run_frame(core_ctx_t* ctx);
const char* core_get_base_path(core_ctx_t* ctx);
void* core_get_emu_ptr();

extern core_ctx_t emu_ctx;


#endif
