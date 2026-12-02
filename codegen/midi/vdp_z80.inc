; TMS9918 / SMS VDP helpers shared by the SMS and ColecoVision players

.DEFINE VDP_DATA    $BE
.DEFINE VDP_CTRL    $BF

.MACRO VDP_REG ARGS REG, VALUE
        ld a,VALUE
        out (VDP_CTRL),a
        ld a,$80|REG
        out (VDP_CTRL),a
.ENDM

; copies LEN bytes from SRC to the vdp address/command CMD
.MACRO VDP_COPY ARGS CMD, SRC, LEN
        ld a,<CMD
        out (VDP_CTRL),a
        ld a,>CMD
        out (VDP_CTRL),a
        ld hl,SRC
        ld bc,LEN
        call vcopy
.ENDM
