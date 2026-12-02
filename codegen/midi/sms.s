; Sega Master System MIDI player: start of bank 0 (the rest is filled by the backend).
; The stream is read from bank 2 on through slot 2 ($8000-$BFFF, mapper
; register $FFFF); register writes go to the SN76489 port. TILES, MAP and the
; "TMR SEGA" header are filled by src/midi/backend_sms.c (see
; include/midi/players.h).

.MEMORYMAP
DEFAULTSLOT 0
SLOT 0 $0000 $1000
.ENDME
.ROMBANKMAP
BANKSTOTAL 1
BANKSIZE $1000
BANKS 1
.ENDRO
.EMPTYFILL $FF

.DEFINE TILES       $1000       ; 448 tiles, 4bpp
.DEFINE MAP         $4800       ; 32x24 words

.DEFINE BANKED
.DEFINE WINDOW      $8000
.DEFINE WINDOW_END  $C000
.DEFINE BANK_REG    $FFFF
.DEFINE BANK_VAR    $C000
.DEFINE FIRST_BANK  2

.INCLUDE "vdp_z80.inc"

.MACRO WRITE
        out (c),a                           ; c = psg port
.ENDM
.MACRO WAIT_FRAME
        halt                                ; one vblank interrupt per frame
.ENDM

.BANK 0 SLOT 0
.ORGA $0000
        di
        im 1
        jp start

.ORGA $0038                                 ; vblank irq: reading the status acks it
        push af
        in a,(VDP_CTRL)
        pop af
        ei
        reti

.ORGA $0066                                 ; pause button
        retn

start:
        ld sp,$DFF0
        VDP_REG 0, $04                      ; mode 4
        VDP_REG 1, $80                      ; display off
        VDP_REG 2, $FF                      ; names at $3800
        VDP_REG 3, $FF
        VDP_REG 4, $FF
        VDP_REG 5, $FF                      ; sprites at $3F00
        VDP_REG 6, $FB
        VDP_REG 7, $00
        VDP_REG 8, $00
        VDP_REG 9, $00
        VDP_REG 10, $FF
        VDP_COPY $4000, TILES, 448 * 32
        VDP_COPY $7800, MAP, 32 * 24 * 2
        VDP_COPY $7F00, sat, 1
        VDP_COPY $C000, palette, 32
        VDP_REG 1, $E0                      ; display + vblank irq
        ei

.INCLUDE "stream_z80.inc"

; copies bc bytes from hl to the vdp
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
palette:
        .DB $3F, $00                        ; white background, black text
        .DSB 30, $3F
