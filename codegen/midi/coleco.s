; ColecoVision MIDI player: cartridge at $8000 (the bios is required).
; The stream follows at STREAM; register writes go to the SN76489 port.
; TILES and MAP are filled by src/midi/backend_sms.c (see include/midi/players.h).

.MEMORYMAP
DEFAULTSLOT 0
SLOT 0 $8000 $1300
.ENDME
.ROMBANKMAP
BANKSTOTAL 1
BANKSIZE $1300
BANKS 1
.ENDRO
.EMPTYFILL $FF

.DEFINE TILES       $8800       ; 256 tiles, 1bpp (graphics mode I)
.DEFINE MAP         $9000       ; 32x24 names
.DEFINE STREAM      $9300

.INCLUDE "vdp_z80.inc"

.MACRO WRITE
        out (c),a                           ; c = psg port
.ENDM
.MACRO WAIT_FRAME
        halt                                ; one vblank nmi per frame
.ENDM

.BANK 0 SLOT 0
.ORGA $8000
        .DB $55, $AA                        ; skip the bios title screen
        .DW 0, 0, 0, 0
        .DW start
        .REPT 6                             ; rst 8..30
        ret
        nop
        nop
        .ENDR
        ei                                  ; rst 38
        reti
        jp nmi                              ; $8021: nmi

nmi:    push af                             ; reading the status acks the nmi
        in a,(VDP_CTRL)
        pop af
        retn

start:
        di
        ld sp,$7400
        VDP_REG 0, $00                      ; graphics mode I
        VDP_REG 1, $80                      ; display off
        VDP_REG 2, $06                      ; names at $1800
        VDP_REG 3, $80                      ; colors at $2000
        VDP_REG 4, $00                      ; patterns at $0000
        VDP_REG 5, $36                      ; sprites at $1B00
        VDP_REG 6, $07
        VDP_REG 7, $0F                      ; white backdrop
        in a,(VDP_CTRL)
        VDP_COPY $4000, TILES, 256 * 8
        VDP_COPY $5800, MAP, 32 * 24
        VDP_COPY $6000, colors, 32
        VDP_COPY $5B00, sat, 1
        VDP_REG 1, $E0                      ; display + vblank nmi

.INCLUDE "stream_z80.inc"

vcopy:
        ld a,(hl)
        out (VDP_DATA),a
        inc hl
        dec bc
        ld a,b
        or c
        jr nz,vcopy
        ret

sat:    .DB $D0                             ; no sprites
colors: .DSB 32, $1F                        ; black on white
