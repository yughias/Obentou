; Pac-Man hardware MIDI player: start of the 16 KiB program rom, the stream
; follows at STREAM. Register writes go to the Namco WSG ($5000 + reg). VRAM
; (the tile codes) is filled by src/midi/backend_pacman.c (see
; include/midi/players.h).

.MEMORYMAP
DEFAULTSLOT 0
SLOT 0 $0000 $0C00
.ENDME
.ROMBANKMAP
BANKSTOTAL 1
BANKSIZE $0C00
BANKS 1
.ENDRO
.EMPTYFILL $FF

.DEFINE VRAM        $0800       ; image of the tile codes at $4000
.DEFINE STREAM      $0C00
.DEFINE STACK       $4FC0

.MACRO WRITE                                ; register c at $50xx
        ld e,c
        ld d,$50
        ld (de),a
.ENDM
.MACRO WAIT_FRAME
        halt                                ; one vblank irq per frame
.ENDM

.BANK 0 SLOT 0
.ORGA $0000
        di
        ld sp,STACK
        im 1
        jp start

.ORGA $0038                                 ; vblank irq
        push af
        xor a
        ld ($5000),a                        ; ack: irq off...
        ld ($50C0),a                        ; watchdog
        inc a
        ld ($5000),a                        ; ...and on again
        pop af
        ei
        reti

start:
        xor a
        ld ($5000),a                        ; irq off
        ld ($5001),a                        ; sound off
        out ($00),a                         ; irq vector
        ld hl,$4000                         ; clear video, palette and work ram
        ld de,$4001
        ld bc,$0FFF
        ld (hl),a
        ldir
        ld hl,$5040                         ; clear the sound and sprite registers
        ld b,$30
clear_regs:
        ld (hl),a
        inc hl
        djnz clear_regs
        ld hl,VRAM                          ; tile codes
        ld de,$4000
        ld bc,$0400
        ldir
        ld a,1
        ld ($5000),a                        ; irq on
        ei

.INCLUDE "stream_z80.inc"
