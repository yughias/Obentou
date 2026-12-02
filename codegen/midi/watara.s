; Watara Supervision MIDI player: last bank of the rom, fixed at $C000.
; The stream is read through the $8000-$BFFF window (bank in bits 5-7 of
; $2026, bit 0 keeps the vblank nmi on), register writes go to $2000 + reg.
; BITMAP and the drum samples at ADMA are filled by src/midi/backend_watara.c
; (see include/midi/players.h).

.MEMORYMAP
DEFAULTSLOT 0
SLOT 0 $C000 $4000
.ENDME
.ROMBANKMAP
BANKSTOTAL 1
BANKSIZE $4000
BANKS 1
.ENDRO
.EMPTYFILL $FF

.DEFINE BITMAP      $C200       ; 160 rows of 48 bytes, 2bpp
.DEFINE ADMA        $E000       ; drum samples

.DEFINE ZP_PTR      $00
.DEFINE ZP_BANK     $02
.DEFINE ZP_FRAME    $03
.DEFINE ZP_DST      $04
.DEFINE IO_BASE     $2000
.DEFINE WINDOW      $8000
.DEFINE WINDOW_END  $C000
.DEFINE FIRST_BANK  0

.MACRO BANK_SWITCH
        asl a
        asl a
        asl a
        asl a
        asl a
        ora #$01
        sta $2026
.ENDM

.BANK 0 SLOT 0
.ORGA $C000

reset:
        sei                                 ; irqs stay masked: frames come from the nmi
        cld
        ldx #$FF
        txs
        lda #0
        sta ZP_FRAME.b
        sta $2002                           ; scroll x, y
        sta $2003
        lda #160
        sta $2000                           ; lcd size x, y
        sta $2001

        lda #<BITMAP                        ; bitmap -> vram $4000, 30 pages
        sta ZP_PTR.b
        lda #>BITMAP
        sta ZP_PTR+1.b
        lda #$00
        sta ZP_DST.b
        lda #$40
        sta ZP_DST+1.b
        ldx #30
        ldy #0
vcopy:
        lda (ZP_PTR.b),y
        sta (ZP_DST.b),y
        iny
        bne vcopy
        inc ZP_PTR+1.b
        inc ZP_DST+1.b
        dex
        bne vcopy

.INCLUDE "stream_6502.inc"

nmi:    inc ZP_FRAME.b
irq:    rti

.ORGA $FFFA
        .DW nmi, reset, irq
