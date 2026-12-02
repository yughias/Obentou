; Gamate MIDI player: bank 0 of the cartridge, mapped at $6000 (the bios is
; required). The bios calls the entries of the cc65 compatible header with jsr;
; its irq runs at ~135 Hz and one irq is one stream frame. The stream is read
; through the $A000-$DFFF window (bank selected writing to $C000), register
; writes go to the AY ($4000 + reg). BITMAP is filled by src/midi/backend_gamate.c
; (see include/midi/players.h), the checksum at $6000 too.

.MEMORYMAP
DEFAULTSLOT 0
SLOT 0 $6000 $1000
.ENDME
.ROMBANKMAP
BANKSTOTAL 1
BANKSIZE $1000
BANKS 1
.ENDRO
.EMPTYFILL $00

.DEFINE BITMAP      $8000       ; 160x150, 32 bytes per row, both planes

.DEFINE ZP_IRQ_CTRL $0C         ; bios: cartridge irq called when != 0
.DEFINE ZP_FRAME    $12
.DEFINE ZP_PTR      $13
.DEFINE ZP_BANK     $15
.DEFINE IO_BASE     $4000
.DEFINE WINDOW      $A000
.DEFINE WINDOW_END  $E000
.DEFINE FIRST_BANK  1

.MACRO BANK_SWITCH
        sta $C000
.ENDM

.BANK 0 SLOT 0
.ORGA $6000
        .DW 0                               ; +00 checksum
        .DB 1, 0, 1                         ; +02 flags
        .DB "COPYRIGHT BIT CORPORATION", 0, $FF
        jmp start                           ; +20 reset
        jmp nmi                             ; +23 nmi
        jmp irq                             ; +26 irq

start:
        sei
        cld
        ldx #$FF
        txs
        lda #0
        sta ZP_IRQ_CTRL.b
        sta ZP_FRAME.b
        sta $5001                           ; lcd: x increment
        sta $5002                           ; scroll
        sta $5003
        ldx #$00                            ; plane 0 then plane 1 ($80)
lcd_plane:
        stx $5004
        lda #0
        sta $5005
        lda #<BITMAP
        sta ZP_PTR.b
        lda #>BITMAP
        sta ZP_PTR+1.b
        ldy #19                             ; 19 pages >= 32 * 150 bytes
        jsr copy_pages
        txa
        eor #$80
        tax
        bne lcd_plane
        lda #1
        sta ZP_IRQ_CTRL.b
        cli

.INCLUDE "stream_6502.inc"

; copies y pages from (ptr) to the lcd data port; preserves x
copy_pages:
        txa
        pha
        ldx #0
copy_byte:
        lda (ZP_PTR.b,x)
        sta $5007
        inc ZP_PTR.b
        bne copy_byte
        inc ZP_PTR+1.b
        dey
        bne copy_byte
        pla
        tax
        rts

irq:    inc ZP_FRAME.b                      ; called by the bios with jsr
nmi:    rts
