@ Game Boy Advance MIDI player (GNU as, ARM).
@ PSG: stream registers are the low byte of the I/O address ($04000000 + reg).
@ DMA sound: 4 software mixed wavetable voices, 2 on FIFO A and 2 on FIFO B;
@ the stream writes their parameters through the virtual registers $C0-$FB,
@ mapped to IWRAM ($03000000 + reg): voice k at $C0 + 16k: +0 phase,
@ +4 step, +8 volume (0-64), +9 wave.
@ Timer 0 reloads every 924 cycles: 18157 Hz, exactly 304 samples per frame.
@ At every vblank the DMAs restart from the buffers mixed in the previous frame
@ and the next ones are mixed.
@ WAVES, BITMAP, the stream at STREAM and the header fields are filled by
@ src/midi/backend_gb.c (see include/midi/players.h).

        .equ WAVES,     0x08000800      @ 8 waves of 32 signed bytes
        .equ BITMAP,    0x08001000      @ 240x160 mode 3 bitmap
        .equ STREAM,    0x08014000

        .equ MIX_PERIOD, 924
        .equ MIX_SAMPLES, 304
        .equ VARS,      0x030000A0      @ offset of the buffer being played
        .equ VOICES,    0x030000C0
        .equ BUFA,      0x03000200      @ 2 x 304 bytes for FIFO A
        .equ BUFB,      BUFA + 2 * MIX_SAMPLES

        .arm
        .section .text
        .global _start
_start:
        b       start
        .space  0xC0 - 4                @ header, filled by the backend

start:
        mov     r0, #0x04000000
        ldr     sp, =0x03007F00
        @ clear the first 2 KiB of iwram (voices and mix buffers)
        mov     r1, #0x03000000
        mov     r2, #0
        mov     r3, #0x200
clear:  str     r2, [r1], #4
        subs    r3, r3, #1
        bne     clear
        mov     r7, #0x03000000          @ base of the virtual registers

        ldr     r1, =0x0403
        strh    r1, [r0]                @ mode 3, bg2
        ldr     r1, =BITMAP
        mov     r2, #0x06000000
        ldr     r3, =240 * 160 * 2 / 4
copy:   ldr     r5, [r1], #4
        str     r5, [r2], #4
        subs    r3, r3, #1
        bne     copy

        mov     r1, #0x80
        strb    r1, [r0, #0x84]         @ sound on
        ldr     r1, =0xBB0E             @ psg 100%, dma A/B 100% both sides, timer 0
        strh    r1, [r0, #0x82]
        ldr     r1, =0x00800000 | (0x10000 - MIX_PERIOD)
        str     r1, [r0, #0x100]        @ timer 0
        ldr     r1, =0x040000A0
        str     r1, [r0, #0xC0]         @ DMA1 -> FIFO A
        ldr     r1, =0x040000A4
        str     r1, [r0, #0xCC]         @ DMA2 -> FIFO B

restart:
        ldr     r4, =STREAM
loop:
        ldrb    r1, [r4], #1
        cmp     r1, #0xFE
        beq     wait
        cmp     r1, #0xFF
        beq     restart
        ldrb    r2, [r4], #1
        cmp     r1, #0xC0
        strccb  r2, [r0, r1]            @ i/o register
        strcsb  r2, [r7, r1]            @ soft voice parameter
        b       loop

wait:
        ldrb    r5, [r4], #1
wait_leave:
        ldrh    r3, [r0, #6]            @ VCOUNT
        cmp     r3, #160
        beq     wait_leave
wait_vblank:
        ldrh    r3, [r0, #6]
        cmp     r3, #160
        bne     wait_vblank
        bl      audio_frame
        subs    r5, r5, #1
        bne     wait_leave
        b       loop

@ restarts the DMAs from the buffers mixed in the previous frame, mixes the next
audio_frame:
        stmfd   sp!, {r1-r6, lr}
        ldr     r1, =VARS
        ldr     r6, [r1]                @ 0 or 304
        ldr     r3, =BUFA
        add     r3, r3, r6
        ldr     r12, =0xB640            @ enable, fifo timing, 32 bit, repeat, fixed dst
        mov     r2, #0
        strh    r2, [r0, #0xC6]
        str     r3, [r0, #0xBC]
        strh    r12, [r0, #0xC6]
        add     r3, r3, #2 * MIX_SAMPLES
        strh    r2, [r0, #0xD2]
        str     r3, [r0, #0xC8]
        strh    r12, [r0, #0xD2]
        eor     r6, r6, #MIX_SAMPLES
        str     r6, [r1]
        ldr     r1, =BUFA
        add     r1, r1, r6
        ldr     r2, =VOICES
        add     r3, r2, #16
        bl      mix2
        ldr     r1, =BUFB
        add     r1, r1, r6
        ldr     r2, =VOICES + 32
        add     r3, r2, #16
        bl      mix2
        ldmfd   sp!, {r1-r6, pc}

@ mixes 304 samples of the voices r2 and r3 into the buffer r1:
@ phase += step; out = (wave[phase >> 27] * vol + ...) >> 7
mix2:
        stmfd   sp!, {r4-r11, lr}
        ldr     r4, [r2]                @ phase, step, volume, wave of voice a
        ldr     r5, [r2, #4]
        ldrb    r6, [r2, #8]
        ldrb    r7, [r2, #9]
        ldr     r8, [r3]                @ ... of voice b
        ldr     r9, [r3, #4]
        ldrb    r10, [r3, #8]
        ldrb    r11, [r3, #9]
        stmfd   sp!, {r2, r3}
        ldr     r12, =WAVES
        add     r7, r12, r7, lsl #5
        add     r11, r12, r11, lsl #5
        mov     lr, #MIX_SAMPLES
mix_loop:
        add     r4, r4, r5
        mov     r2, r4, lsr #27
        ldrsb   r2, [r7, r2]
        mul     r3, r2, r6
        add     r8, r8, r9
        mov     r2, r8, lsr #27
        ldrsb   r2, [r11, r2]
        mla     r3, r2, r10, r3
        mov     r3, r3, asr #7
        strb    r3, [r1], #1
        subs    lr, lr, #1
        bne     mix_loop
        ldmfd   sp!, {r2, r3}
        str     r4, [r2]
        str     r8, [r3]
        ldmfd   sp!, {r4-r11, pc}

        .ltorg
