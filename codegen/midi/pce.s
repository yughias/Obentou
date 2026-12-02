; PC Engine MIDI player. The image covers $A000-$FFFF: banks 1-2 (splash,
; mapped at $A000 with MPR5/6) and bank 0 (player, $E000 with MPR7).
; The stream is read from bank 3 on through the $8000-$9FFF window (MPR4),
; register writes go to the PSG ($0800 + reg). TILES and BAT are filled by
; src/midi/backend_pce.c (see include/midi/players.h).

.MEMORYMAP
DEFAULTSLOT 0
SLOT 0 $A000 $6000
.ENDME
.ROMBANKMAP
BANKSTOTAL 1
BANKSIZE $6000
BANKS 1
.ENDRO
.EMPTYFILL $FF

.DEFINE TILES       $A000       ; 448 tiles, 4bpp
.DEFINE BAT         $D800       ; 32x32 words

.DEFINE ZP_PTR      $00
.DEFINE ZP_BANK     $02
.DEFINE ZP_FRAME    $03
.DEFINE IO_BASE     $0800
.DEFINE WINDOW      $8000
.DEFINE WINDOW_END  $A000
.DEFINE FIRST_BANK  3

.MACRO BANK_SWITCH
        tam #$10                            ; MPR4
.ENDM

.MACRO VDC ARGS REG, VALUE
        st0 #REG
        st1 #<VALUE
        st2 #>VALUE
.ENDM

.BANK 0 SLOT 0
.ORGA $E000

reset:
        sei
        csh
        cld
        lda #$FF
        tam #$01                            ; MPR0: i/o
        lda #$F8
        tam #$02                            ; MPR1: ram (zero page, stack)
        lda #$01
        tam #$20                            ; MPR5, MPR6: splash
        lda #$02
        tam #$40
        ldx #$FF
        txs
        lda #$07
        sta $1402                           ; irqs off
        lda #0
        sta ZP_FRAME.b
        sta $0400                           ; vce: 5 MHz

        VDC $05, $0000                      ; display off
        VDC $09, $0000                      ; 32x32 bat
        VDC $0A, $0202                      ; hsr
        VDC $0B, $031F                      ; hdr: 256 pixels
        VDC $0C, $0F02                      ; vpr
        VDC $0D, $00EF                      ; vdw: 240 lines
        VDC $0E, $0003                      ; vcr
        VDC $07, $0000                      ; scroll
        VDC $08, $0000
        VDC $00, $1000                      ; tiles at vram $1000
        st0 #$02
        tia TILES, $0002, $3800
        VDC $00, $0000                      ; bat at vram $0000
        st0 #$02
        tia BAT, $0002, $0800

        lda #0                              ; palette: 0 white, 1 black
        sta $0402
        sta $0403
        lda #$FF
        sta $0404
        lda #$01
        sta $0405
        lda #0
        sta $0404
        sta $0405

        VDC $05, $0088                      ; background + vblank irq
        lda #$05
        sta $1402                           ; irq1 (vdc) only
        lda $0000.w                         ; ack (absolute: $00 would be zero page)
        cli

.INCLUDE "stream_6502.inc"

irq1:
        pha
        lda $0000.w                         ; ack the vdc
        inc ZP_FRAME.b
        pla
irq_none:
        rti

.ORGA $FFF6
        .DW irq_none, irq1, irq_none, irq_none, reset
