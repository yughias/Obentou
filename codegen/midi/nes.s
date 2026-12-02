; NES MIDI player: UNROM (mapper 2), this is the fixed bank at $C000.
; The stream is read from the switchable banks at $8000; register writes go to
; the APU ($4000 + reg). Regions filled by src/midi/backend_nes.c (see
; include/midi/players.h): MAP, TILES and the DMC drum samples at DMC.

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

.DEFINE MAP         $C800       ; 32x30 names + 64 attributes
.DEFINE TILES       $D000       ; 256 tiles, 1bpp duplicated in both planes
.DEFINE DMC         $E000       ; drum samples, written by the backend

.DEFINE ZP_PTR      $00
.DEFINE ZP_BANK     $02
.DEFINE ZP_CNT      $03
.DEFINE ZP_FRAME    $05
.DEFINE IO_BASE     $4000
.DEFINE WINDOW      $8000
.DEFINE WINDOW_END  $C000
.DEFINE FIRST_BANK  0

; the bank number is written over a rom byte with the same value (bus conflicts)
.MACRO BANK_SWITCH
        tay
        sta banktable.w,y
.ENDM

.BANK 0 SLOT 0
.ORGA $C000

reset:
        sei
        cld
        ldx #$40
        stx $4017                   ; no apu frame irq
        ldx #$FF
        txs
        inx
        stx $2000                   ; nmi off
        stx $2001                   ; rendering off
        stx $4010                   ; no dmc irq
        stx ZP_FRAME.b
        bit $2002
vbl1:   bit $2002
        bpl vbl1
vbl2:   bit $2002
        bpl vbl2

        lda #$00                    ; tiles -> chr ram $0000
        sta $2006
        sta $2006
        lda #<TILES
        ldx #>TILES
        ldy #$10                    ; 16 pages
        jsr copy_pages
        lda #$20                    ; names + attributes -> $2000
        sta $2006
        lda #$00
        sta $2006
        lda #<MAP
        ldx #>MAP
        ldy #$04
        jsr copy_pages
        lda #$3F                    ; palette: white background, black text
        sta $2006
        lda #$00
        sta $2006
        lda #$30
        sta $2007
        lda #$0F
        sta $2007
        sta $2007
        sta $2007
        lda #0
        sta $2005
        sta $2005
vbl3:   bit $2002
        bpl vbl3
        lda #$80
        sta $2000                   ; nmi on
        lda #$0A
        sta $2001                   ; background on

.INCLUDE "stream_6502.inc"

; copies y pages from a/x (lo/hi) to $2007
copy_pages:
        sta ZP_PTR.b
        stx ZP_PTR+1.b
        ldx #0
copy_byte:
        lda (ZP_PTR.b,x)
        sta $2007
        inc ZP_PTR.b
        bne copy_byte
        inc ZP_PTR+1.b
        dey
        bne copy_byte
        rts

nmi:    inc ZP_FRAME.b
irq:    rti

banktable:
        .DB 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15

.ORGA $FFFA
        .DW nmi, reset, irq
