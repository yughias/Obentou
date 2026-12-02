#ifndef __UTILS_ARGUMENT_
#define __UTILS_ARGUMENT_

void argument_get(const char** rom_path, const char** bios_path, const char** force_core, int* autorun, const char** midi_path, const char** midi_out);
void argument_get_default_bios(char* path, const char* core_name);
void argument_set_default_bios(const char* path, const char* core_name);
const char* argument_get_ini_path();
void argument_update_recents(const char* rom_path, const char* bios_path);

void argument_get_path(char* path, const char* section, const char* key);
void argument_set_path(const char* path, const char* section, const char* key);

#endif