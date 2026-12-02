# Assembles the MIDI players into assets/midi/*.bin (committed, the normal
# build of Obentou only needs gcc). Run "make midi-players" from the root.
#
# Tools (all available for Windows, Linux and macOS):
#   WLA-DX  https://github.com/vhelin/wla-dx  (wla-gb, wla-6502, wla-65c02,
#           wla-huc6280, wla-z80, wlalink)
#   GNU binutils for ARM (arm-none-eabi-as/ld/objcopy), e.g. the MSYS2 package
#           mingw-w64-ucrt-x86_64-arm-none-eabi-binutils
# Set WLA_DIR / ARM_PREFIX when the tools are not in the PATH.

WLA_DIR    ?=
ARM_PREFIX ?= arm-none-eabi-
OUT        := ../../assets/midi

PLAYERS := gb gba nes gamate watara pce sms coleco speccy pv1000 pacman

all: $(addprefix $(OUT)/, $(addsuffix .bin, $(PLAYERS)))

# player, assembler
define WLA_PLAYER
$(OUT)/$(1).bin: $(1).s $(wildcard *.inc)
	@mkdir -p $(OUT)
	$(WLA_DIR)wla-$(2) -o $(1).o $(1).s
	printf "[objects]\n$(1).o\n" > $(1).link
	$(WLA_DIR)wlalink -r $(1).link $$@
	rm -f $(1).o $(1).link
endef

$(eval $(call WLA_PLAYER,gb,gb))
$(eval $(call WLA_PLAYER,nes,6502))
$(eval $(call WLA_PLAYER,gamate,6502))
$(eval $(call WLA_PLAYER,watara,65c02))
$(eval $(call WLA_PLAYER,pce,huc6280))
$(eval $(call WLA_PLAYER,sms,z80))
$(eval $(call WLA_PLAYER,coleco,z80))
$(eval $(call WLA_PLAYER,speccy,z80))
$(eval $(call WLA_PLAYER,pv1000,z80))
$(eval $(call WLA_PLAYER,pacman,z80))

$(OUT)/gba.bin: gba.s gba.ld
	@mkdir -p $(OUT)
	$(ARM_PREFIX)as -mcpu=arm7tdmi -o gba.o gba.s
	$(ARM_PREFIX)ld -T gba.ld -o gba.elf gba.o
	$(ARM_PREFIX)objcopy -O binary gba.elf $@
	rm -f gba.o gba.elf

clean:
	rm -f $(addprefix $(OUT)/, $(addsuffix .bin, $(PLAYERS)))

.PHONY: all clean
