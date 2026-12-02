#ifndef __MIDI_H__
#define __MIDI_H__

#include "types.h"
#include "utils/archive.h"

/*
 * Obentou MIDI player.
 *
 * A MIDI file is converted into a ROM (or ROM set / snapshot) for the
 * requested core. The ROM contains a tiny player that, once per frame,
 * writes a precomputed list of values into the sound chip registers and
 * shows a "Obentou MIDI player" splash screen.
 *
 * midi_build_archive() returns an in-memory archive ready to be passed to
 * core->detect()/core->init(), or NULL on error (unsupported core, invalid
 * MIDI file...). The returned archive must be released with archive_free().
 */
archive_t* midi_build_archive(const char* midi_path, const char* core_name);

/* true if the core has a MIDI backend */
bool midi_core_supported(const char* core_name);

/* true if the generated rom can only run with a bios (default bios is used) */
bool midi_core_needs_bios(const char* core_name);

/* print the list of cores supporting --midi on stdout */
void midi_print_supported_cores();

/* saves the generated rom: a .zip out_path gets every file of the archive,
 * otherwise a single-file archive is written exactly to out_path and the
 * files of a romset are written in the directory of out_path */
bool midi_dump_archive(const archive_t* archive, const char* out_path);

#endif
