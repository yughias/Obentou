#include "utils/archive.h"
#include "utils/vec.h"

#include <stdlib.h>
#include <string.h>

#include "zip.h"

#if defined(_WIN32) || defined(_WIN64)
    #define strcasecmp _stricmp
#endif

DEFINE_VEC(files, file_t)

typedef struct archive_t {
    char path[FILENAME_MAX];
    files_t files;
} archive_t;

static void archive_load_zip(archive_t* archive, const char* filename) {
    struct zip_t *zip = zip_open(filename, 0, 'r');
    int n = zip_entries_total(zip);
    for (int i = 0; i < n; ++i) {
        zip_entry_openbyindex(zip, i);
        const char *name = zip_entry_name(zip);
        int isdir = zip_entry_isdir(zip);
        if (!isdir) {
            files_push_empty(&archive->files);
            file_t* file = &archive->files.data[archive->files.size - 1];
            strcpy(file->path, name);
            zip_entry_read(zip, (void**)(&file->data), &file->size);
        }
        zip_entry_close(zip);
    }
    zip_close(zip);
}

archive_t* archive_load(const char* filename) {
    archive_t* archive = malloc(sizeof(archive_t));
    files_init(&archive->files);
    if(!filename || !filename[0]){
        strcpy(archive->path, "");
        return archive;
    }
    strcpy(archive->path, filename);
    const char* ext = path_get_ext(filename);
    if(!strcmp(ext, "zip")){
        archive_load_zip(archive, filename);
    } else {
        files_push_empty(&archive->files);
        file_t* file = &archive->files.data[0];
        if(!file_load(file, filename, true)){
            files_pop(&archive->files);
            printf("Failed to load %s\n", filename);
        }
    }
    return archive;
}

void archive_free(archive_t* archive) {
    if(!archive)
        return;
    for(int i = 0; i < archive->files.size; i++){
        file_delete(&archive->files.data[i]);
    }
    files_free(&archive->files);
    free(archive);
}

file_t* archive_get_file_by_ext(const archive_t* archive, const char* ext) {
    if(!archive)
        return NULL;
    for(int i = 0; i < archive->files.size; i++){
        file_t* file = &archive->files.data[i];
        if(!strcasecmp(path_get_ext(file->path), ext)){
            return file;
        }
    }
    return NULL;
}

const char* archive_get_path(const archive_t* archive) {
    return archive->path;
}

file_t* archive_get_file_by_name(const archive_t* archive, const char* name) {
    if (!archive || !name)
        return NULL;
    for (int i = 0; i < archive->files.size; i++) {
        file_t* file = &archive->files.data[i];
        /* Determine the basename: last path component after '/' or '\' */
        const char* basename = file->path;
        for (const char* p = file->path; *p; p++) {
            if (*p == '/' || *p == '\\')
                basename = p + 1;
        }
        if (!strcasecmp(basename, name))
            return file;
    }
    return NULL;
}

bool archive_is_empty(const archive_t* archive) {
    return !archive || !archive->path[0];
}
archive_t* archive_create(const char* virtual_path) {
    archive_t* archive = malloc(sizeof(archive_t));
    files_init(&archive->files);
    snprintf(archive->path, sizeof(archive->path), "%s", virtual_path ? virtual_path : "");
    return archive;
}

void archive_add_file(archive_t* archive, const char* name, const u8* data, size_t size) {
    files_push_empty(&archive->files);
    file_t* file = &archive->files.data[archive->files.size - 1];
    snprintf(file->path, sizeof(file->path), "%s", name);
    file->data = malloc(size ? size : 1);
    memcpy(file->data, data, size);
    file->size = size;
}

size_t archive_get_file_count(const archive_t* archive) {
    return archive ? archive->files.size : 0;
}

file_t* archive_get_file(const archive_t* archive, size_t index) {
    if (!archive || index >= archive->files.size)
        return NULL;
    return &archive->files.data[index];
}
