; Casio PV-1000 MIDI player: start of the 32 KiB rom, the stream is at
; STREAM. Register writes go to the I/O ports ($F8-$FB). MAP and TILES are
; filled by src/midi/backend_pv1000.c (see include/midi/players.h).

.MEMORYMAP
DEFAULTSLOT 0
SLOT 0 $0000 $0800
.ENDME
.ROMBANKMAP
BANKSTOTAL 1
BANKSIZE $0800
BANKS 1
.ENDRO
.EMPTYFILL $FF

.DEFINE MAP         $0800       ; 32x24 names (the first 2 columns are hidden)
.DEFINE TILES       $2000       ; 256 rom tiles, 32 bytes each
.DEFINE STREAM      $4000
.DEFINE FRAME       $BB00
.DEFINE STACK       $BC00

.MACRO WRITE
        out (c),a                           ; c = $F8-$FB
.ENDM
.MACRO WAIT_FRAME                           ; the irq handler counts the frames
        ld a,(FRAME)
        ld e,a
wait_irq:
        ld a,(FRAME)
        cp e
        jr z,wait_irq
.ENDM

.BANK 0 SLOT 0
.ORGA $0000
        di
        ld sp,STACK
        jp start

.ORGA $0038                                 ; the vdp raises several irqs per frame:
        push af                             ; status bit 0 marks the first one
        in a,($FC)
        and $01
        jr z,irq_done
        ld a,(FRAME)
        inc a
        ld (FRAME),a
irq_done:
        pop af
        ei
        reti

.ORGA $0066
        retn

start:
        im 1
        ld a,$10|((TILES/$2000)<<5)         ; every tile in rom, at TILES
        out ($FF),a
        ld hl,MAP
        ld de,$B800
        ld bc,32 * 24
        ldir
        xor a
        ld (FRAME),a
        ei

.INCLUDE "stream_z80.inc"
