#include "cores/pacman/audio.h"
#include "utils/sound.h"
#include <string.h>

/* frequency register of each voice: voice 1 has 5 nibbles, voices 2-3
   have 4 nibbles for bits 4-19 */
static u32 pacman_voice_freq(const pacman_t* p, int v)
{
    u32 freq = 0;
    if (v == 0) {
        for (int i = 0; i < 5; i++)
            freq |= (u32)(p->VOICE1_FREQ[i] & 0xF) << (i * 4);
    } else {
        const u8* regs = v == 1 ? p->VOICE2_FREQ_VOL : p->VOICE3_FREQ_VOL;
        for (int i = 0; i < 4; i++)
            freq |= (u32)(regs[i] & 0xF) << (i * 4 + 4);
    }
    return freq;
}

/* one WSG clock (3.072 MHz / 32 = 96 kHz): advances the 3 accumulators */
static void pacman_wsg_tick(pacman_t* p)
{
    if (!p->SOUND_ENABLED)
        return;

    for (int v = 0; v < 3; v++)
        p->voiceAccumulator[v] = (p->voiceAccumulator[v] + pacman_voice_freq(p, v)) & 0xFFFFF;
}

/* current output of the WSG */
static int pacman_wsg_output(pacman_t* p)
{
    if (!p->SOUND_ENABLED)
        return 0;

    const u8 waveforms[3] = { p->SOUND_VOICE1[5], p->SOUND_VOICE2[4], p->SOUND_VOICE3[4] };
    const u8 volumes[3]   = { p->VOICE1_VOLUME, p->VOICE2_FREQ_VOL[4], p->VOICE3_FREQ_VOL[4] };

    int out = 0;
    for (int v = 0; v < 3; v++) {
        u8 idx  = (u8)(p->voiceAccumulator[v] >> 15);
        u8 samp = p->audioROM[32 * (waveforms[v] & 0x7) + idx] & 0xF;
        out += sound_set_channel_sample(samp * (volumes[v] & 0xF), v);
    }
    return out;
}

static void pacman_get_sample(void* userdata, void* sample_data)
{
    pacman_t* p = (pacman_t*)userdata;
    i16 sample = (i16)(pacman_wsg_output(p) * PACMAN_AUDIO_GAIN);
    memcpy(sample_data, &sample, sizeof(sample));
}

void PACMAN_push_sample(pacman_t* p, u64 old_cycles, u64 new_cycles)
{
    /* the WSG is clocked by the cpu clock / 32; PACMAN_CYCLES_PER_FRAME
       is a multiple of 32, so the frame counter can be used directly */
    for (u64 t = old_cycles / PACMAN_WSG_DIVIDER; t < new_cycles / PACMAN_WSG_DIVIDER; t++)
        pacman_wsg_tick(p);

    sound_push_sample((int)(new_cycles - old_cycles), sizeof(i16), p, pacman_get_sample);
}
