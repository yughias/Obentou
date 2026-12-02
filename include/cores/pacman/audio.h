#ifndef __PACMAN_AUDIO_H__
#define __PACMAN_AUDIO_H__

#include "cores/pacman/pacman.h"
#include "SDL3/SDL.h"

#define PACMAN_AUDIO_GAIN 48
/* the Namco WSG is clocked by the cpu clock / 32 (96 kHz) */
#define PACMAN_WSG_DIVIDER 32

void PACMAN_push_sample(pacman_t* p, u64 old_cycles, u64 new_cycles);

#endif
