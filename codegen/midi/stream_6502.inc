; MIDI register stream interpreter, shared by the 6502 players
; (NES, PC Engine, Gamate, Watara).
;
; Stream format: reg, value = write value to IO_BASE + reg
;                $FE n      = wait n frames
;                $FF        = end of the song, start again
;
; The including file defines ZP_PTR (2 bytes), ZP_BANK, ZP_FRAME (incremented
; once per frame by the interrupt handler), IO_BASE, WINDOW, WINDOW_END and
; FIRST_BANK, and the macro BANK_SWITCH that maps the bank in A at WINDOW.

restart:
        lda #FIRST_BANK
        sta ZP_BANK.b
        BANK_SWITCH
        lda #<WINDOW
        sta ZP_PTR.b
        lda #>WINDOW
        sta ZP_PTR+1.b

loop:
        jsr getbyte
        cmp #$FE
        beq wait
        cmp #$FF
        beq restart
        tax
        jsr getbyte
        sta IO_BASE.w,x
        jmp loop

wait:
        jsr getbyte
        tax
wait_frame:
        lda ZP_FRAME.b
wait_irq:
        cmp ZP_FRAME.b
        beq wait_irq
        dex
        bne wait_frame
        jmp loop

; a = (ptr), ptr++, maps the next bank at the end of the window; preserves x
getbyte:
        ldy #0
        lda (ZP_PTR.b),y
        inc ZP_PTR.b
        bne getbyte_done
        inc ZP_PTR+1.b
        pha
        lda ZP_PTR+1.b
        cmp #>WINDOW_END
        bne getbyte_same
        lda #>WINDOW
        sta ZP_PTR+1.b
        inc ZP_BANK.b
        lda ZP_BANK.b
        BANK_SWITCH
getbyte_same:
        pla
getbyte_done:
        rts
