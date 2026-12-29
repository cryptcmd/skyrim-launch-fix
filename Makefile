# Skyrim Launch Fix - builds skyrim-launch-fix.elf with ps5-payload-sdk

ifndef PS5_PAYLOAD_SDK
    $(error PS5_PAYLOAD_SDK is undefined)
endif
include $(PS5_PAYLOAD_SDK)/toolchain/prospero.mk

VERSION := 1.0.0
ELF     := skyrim-launch-fix.elf
CFLAGS  := -O2 -Wall -Wextra -Werror -DVERSION='"$(VERSION)"'

all: $(ELF)

$(ELF): src/main.c
	$(CC) $(CFLAGS) -o $@ $^

clean:
	rm -f $(ELF)

.PHONY: all clean
