#include "midi/midi.h"
#include "midi/midi_internal.h"

#include "utils/file.h"

#include <stdlib.h>
#include <string.h>
#include "SDL3/SDL.h"
#include "zip.h"

static const midi_backend_t* backends[] = {
    &midi_backend_gb,
    &midi_backend_gba,
    &midi_backend_nes,
    &midi_backend_sms,
    &midi_backend_coleco,
    &midi_backend_pce,
    &midi_backend_speccy,
    &midi_backend_gamate,
    &midi_backend_watara,
    &midi_backend_pv1000,
    &midi_backend_pacman,
};

#define N_BACKENDS (sizeof(backends) / sizeof(backends[0]))

static const midi_backend_t* find_backend(const char* core_name){
    if(!core_name)
        return NULL;
    for(size_t i = 0; i < N_BACKENDS; i++)
        if(!SDL_strcasecmp(backends[i]->core, core_name))
            return backends[i];
    return NULL;
}

bool midi_core_supported(const char* core_name){
    return find_backend(core_name) != NULL;
}

bool midi_core_needs_bios(const char* core_name){
    const midi_backend_t* backend = find_backend(core_name);
    return backend && backend->needs_bios;
}

void midi_print_supported_cores(){
    printf("Cores supported by --midi:\n");
    for(size_t i = 0; i < N_BACKENDS; i++)
        printf("  %-8s %s\n", backends[i]->core, backends[i]->description);
}

bool midi_splash_tiles(splash_t* sp, int width, int height, const char* title, int max_tiles){
    splash_create(sp, width, height, title);
    splash_tileize(sp);
    if(sp->n_tiles <= max_tiles)
        return true;
    splash_free(sp);
    return false;
}

u8* midi_stream_data(const midi_stream_t* s, size_t capacity, size_t* len){
    u8* data = malloc(s->data.size + 1);
    *len = midi_fit_stream(s, capacity, data);
    return data;
}

int midi_rom_banks(size_t data_len, size_t bank_size, int fixed_banks, int min_banks){
    int needed = fixed_banks + (int)((data_len + bank_size - 1) / bank_size);
    int banks = min_banks;
    while(banks < needed)
        banks <<= 1;
    return banks;
}

void midi_add_rom(archive_t* out, const char* title, const char* ext, const u8* data, size_t size){
    char name[96];
    snprintf(name, sizeof(name), "%s.%s", title, ext);
    archive_add_file(out, name, data, size);
}

static void title_from_path(char* title, size_t size, const char* path){
    const char* base = path;
    for(const char* p = path; *p; p++)
        if(*p == '/' || *p == '\\')
            base = p + 1;
    snprintf(title, size, "%s", base);
    char* dot = strrchr(title, '.');
    if(dot && dot != title)
        *dot = 0;
    for(char* p = title; *p; p++)
        if(*p == '_')
            *p = ' ';
}

archive_t* midi_build_archive(const char* midi_path, const char* core_name){
    const midi_backend_t* backend = find_backend(core_name);
    if(!backend){
        printf("MIDI: core %s not supported\n", core_name ? core_name : "(none)");
        midi_print_supported_cores();
        return NULL;
    }

    file_t midi_file;
    if(!file_load(&midi_file, midi_path, true)){
        printf("MIDI: cannot open %s\n", midi_path);
        return NULL;
    }

    midi_score_t score;
    bool ok = midi_score_build(&score, midi_file.data, midi_file.size, &backend->cfg);
    file_delete(&midi_file);
    if(!ok)
        return NULL;
    title_from_path(score.title, sizeof(score.title), midi_path);

    midi_stream_t stream;
    midi_stream_init(&stream);
    midi_stream_set_frame(&stream, 0);
    backend->init_regs(&stream);
    for(int f = 0; f < score.n_frames; f++){
        midi_stream_set_frame(&stream, f);
        backend->frame(&stream, &score.frames[f], f ? &score.frames[f - 1] : NULL);
    }
    midi_stream_end(&stream, score.n_frames);

    printf("MIDI: %s -> %s, %d frames (%.1f s), %zu bytes of register data\n",
        score.title, backend->core, score.n_frames, score.n_frames / score.fps, stream.data.size);

    // "dir/song.mid" -> "dir/song.GBC.mid": .sav and savestates of the
    // generated rom don't collide between different cores
    char virtual_path[FILENAME_MAX];
    snprintf(virtual_path, sizeof(virtual_path), "%s", midi_path);
    char* ext = (char*)path_get_ext(virtual_path);
    if(ext > virtual_path && ext[-1] == '.'){
        char midi_ext[32];
        snprintf(midi_ext, sizeof(midi_ext), "%s", ext);
        snprintf(ext, sizeof(virtual_path) - (ext - virtual_path), "%s.%s", backend->core, midi_ext);
    }
    archive_t* archive = archive_create(virtual_path);
    ok = backend->build(&stream, &score, archive);

    midi_stream_free(&stream);
    midi_score_free(&score);

    if(!ok){
        printf("MIDI: failed to build the rom for %s\n", backend->core);
        archive_free(archive);
        return NULL;
    }
    return archive;
}

static bool save_file(const char* path, const u8* data, size_t size){
    if(!SDL_SaveFile(path, data, size)){
        printf("MIDI: cannot write %s: %s\n", path, SDL_GetError());
        return false;
    }
    printf("MIDI: rom written to %s\n", path);
    return true;
}

static bool save_zip(const archive_t* archive, const char* path){
    struct zip_t* zip = zip_open(path, ZIP_DEFAULT_COMPRESSION_LEVEL, 'w');
    if(!zip){
        printf("MIDI: cannot write %s\n", path);
        return false;
    }
    bool ok = true;
    for(size_t i = 0; i < archive_get_file_count(archive); i++){
        file_t* f = archive_get_file(archive, i);
        ok &= zip_entry_open(zip, f->path) == 0;
        ok &= zip_entry_write(zip, f->data, f->size) == 0;
        ok &= zip_entry_close(zip) == 0;
    }
    zip_close(zip);
    if(ok)
        printf("MIDI: rom written to %s\n", path);
    else
        printf("MIDI: error while writing %s\n", path);
    return ok;
}

bool midi_dump_archive(const archive_t* archive, const char* out_path){
    size_t n = archive_get_file_count(archive);

    // a .zip keeps romsets in a single file, loadable by obentou
    if(!SDL_strcasecmp(path_get_ext(out_path), "zip"))
        return save_zip(archive, out_path);

    if(n == 1){
        file_t* f = archive_get_file(archive, 0);
        return save_file(out_path, f->data, f->size);
    }

    // multi-file roms (romsets): write every file next to out_path
    char dir[FILENAME_MAX];
    snprintf(dir, sizeof(dir), "%s", out_path);
    char* sep = NULL;
    for(char* p = dir; *p; p++)
        if(*p == '/' || *p == '\\')
            sep = p;
    if(sep)
        sep[1] = 0;
    else
        dir[0] = 0;

    bool ok = true;
    for(size_t i = 0; i < n; i++){
        file_t* f = archive_get_file(archive, i);
        char path[FILENAME_MAX * 2];
        snprintf(path, sizeof(path), "%s%s", dir, f->path);
        ok &= save_file(path, f->data, f->size);
    }
    return ok;
}
