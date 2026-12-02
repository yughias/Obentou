; ZX Spectrum MIDI player, part of the 48K snapshot built by
; src/midi/backend_speccy.c (the splash is in the screen memory, the stream at
; STREAM, see include/midi/players.h). Register writes go to the AY through
; the 128K ports $FFFD/$BFFD. IM 2 is used: the rom irq handler needs the
; system variables.

.MEMORYMAP
DEFAULTSLOT 0
SLOT 0 $5B00 $0500
.ENDME
.ROMBANKMAP
BANKSTOTAL 1
BANKSIZE $0500
BANKS 1
.ENDRO
.EMPTYFILL $00

.DEFINE STREAM      $6000

.MACRO WRITE                                ; register c, value a
        ld e,a
        ld a,c
        ld bc,$FFFD
        out (c),a
        ld a,e
        ld b,$BF
        out (c),a
.ENDM
.MACRO WAIT_FRAME
        halt                                ; 50 Hz frame interrupt
.ENDM

.BANK 0 SLOT 0
.ORGA $5B00
        di
        ld sp,$5FFE
        ld a,$5C                            ; im 2 table at $5C00
        ld i,a
        im 2
        ei

.INCLUDE "stream_z80.inc"

.ORGA $5C00                                 ; every vector points to $5D5D
        .DSB 257, $5D
.ORGA $5D5D
        ei
        reti
