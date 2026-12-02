; MIDI register stream interpreter, shared by the Z80 players
; (SMS, ColecoVision, ZX Spectrum, PV-1000, Pac-Man).
;
; Stream format: reg, value = write value to register reg
;                $FE n      = wait n frames
;                $FF        = end of the song, start again
;
; The including file defines the macros WRITE (write A to the register C) and
; WAIT_FRAME (wait one frame, preserving B and HL). Without BANKED the stream
; is read from STREAM; with BANKED it is read through [WINDOW, WINDOW_END),
; the bank number is kept at BANK_VAR and written to BANK_REG.

.MACRO GETBYTE
.IFDEF BANKED
        call getbyte
.ELSE
        ld a,(hl)
        inc hl
.ENDIF
.ENDM

restart:
.IFDEF BANKED
        ld a,FIRST_BANK
        ld (BANK_VAR),a
        ld (BANK_REG),a
        ld hl,WINDOW
.ELSE
        ld hl,STREAM
.ENDIF

loop:
        GETBYTE
        cp $FE
        jr z,wait
        cp $FF
        jr z,restart
        ld c,a
        GETBYTE
        WRITE
        jr loop

wait:
        GETBYTE
        ld b,a
wait_frame:
        WAIT_FRAME
        djnz wait_frame
        jr loop

.IFDEF BANKED
; a = (hl+), maps the next bank at the end of the window
getbyte:
        ld a,(hl)
        inc hl
        push af
        ld a,h
        cp >WINDOW_END
        jr nz,getbyte_ok
        ld h,>WINDOW
        ld a,(BANK_VAR)
        inc a
        ld (BANK_VAR),a
        ld (BANK_REG),a
getbyte_ok:
        pop af
        ret
.ENDIF
