; Game Boy MIDI player: bank 0 of an MBC5 rom. The stream is read from bank 1
; on through the $4000-$7FFF window, register writes go to $FF00 + reg.
; TILES, MAP and the cartridge header ($0104-$014F, Nintendo logo included)
; are filled by src/midi/backend_gb.c (see include/midi/players.h).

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

.DEFINE TILES       $1000       ; 256 tiles, 1bpp duplicated in both planes
.DEFINE MAP         $2000       ; 32x32 names
.DEFINE HRAM_BANK   $80

.BANK 0 SLOT 0
.ORGA $0040
        reti                                ; vblank: only wakes up halt

.ORGA $0100
        nop
        jp start
.ORGA $0104
        .DSB $4C, $00                       ; header, filled by the backend

start:
        di
        ld sp,$FFFE
wait_ly:                                    ; the lcd can be turned off only in vblank
        ldh a,($44)
        cp 144
        jr c,wait_ly
        xor a
        ldh ($40),a

        ld hl,$8000
        ld de,TILES
        ld bc,256 * 16
        call memcpy
        ld hl,$9800
        ld de,MAP
        ld bc,32 * 32
        call memcpy
        ld a,$E4
        ldh ($47),a                         ; BGP
        xor a
        ldh ($42),a                         ; scroll
        ldh ($43),a
        ld a,$91
        ldh ($40),a                         ; LCDC: on, background, tiles at $8000
        ld a,$80
        ldh ($26),a                         ; NR52: sound on
        ld a,$01
        ldh ($FF),a                         ; IE: vblank
        xor a
        ldh ($0F),a
        ei

restart:
        ld a,1
        ldh (HRAM_BANK),a
        ld ($2000),a
        xor a
        ld ($3000),a
        ld hl,$4000

loop:
        call getbyte
        cp $FE
        jr z,wait
        cp $FF
        jr z,restart
        ld c,a
        call getbyte
        ld ($FF00+c),a
        jr loop

wait:
        call getbyte
        ld b,a
wait_frame:
        halt
        nop
        dec b
        jr nz,wait_frame
        jr loop

; a = (hl+), maps the next bank at the end of the window
getbyte:
        ld a,(hl+)
        push af
        ld a,h
        cp $80
        jr nz,getbyte_ok
        ld h,$40
        ldh a,(HRAM_BANK)
        inc a
        ldh (HRAM_BANK),a
        ld ($2000),a
getbyte_ok:
        pop af
        ret

; copies bc bytes from de to hl
memcpy:
        ld a,(de)
        ld (hl+),a
        inc de
        dec bc
        ld a,b
        or c
        jr nz,memcpy
        ret
