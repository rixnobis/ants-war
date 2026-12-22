# Include from a colony Makefile with NAME and SRCS set.
SDK_DIR := $(dir $(lastword $(MAKEFILE_LIST)))
PREFIX ?= mipsel-none-elf
CC := $(PREFIX)-gcc
OBJCOPY := $(PREFIX)-objcopy
NM := $(PREFIX)-nm
ARCH := -march=mips1 -mabi=32 -EL -mno-abicalls -fno-pic -G0
CFLAGS += $(ARCH) -O2 -ffreestanding -nostdlib -fno-builtin -Wall -Wextra -I$(SDK_DIR)
LDFLAGS += $(ARCH) -nostdlib -ffreestanding -Wl,-T,$(SDK_DIR)ants.ld -Wl,--no-warn-rwx-segments
SRCS ?= $(NAME).c
OBJS := $(SRCS:.c=.o) sdklib.o sdkcrt0.o

all: $(NAME).ps-exe

%.o: %.c $(SDK_DIR)ants.h Makefile
	$(CC) $(CFLAGS) -c -o $@ $<

sdklib.o: $(SDK_DIR)lib.c
	$(CC) $(CFLAGS) -c -o $@ $<

sdkcrt0.o: $(SDK_DIR)crt0.s
	$(CC) $(ARCH) -c -o $@ $<

$(NAME).elf: $(OBJS) $(SDK_DIR)ants.ld
	$(CC) $(LDFLAGS) -o $@ $(OBJS) -Wl,-Map,$(NAME).map

$(NAME).ps-exe: $(NAME).elf
	$(OBJCOPY) -O binary $< $(NAME).bin
	python3 $(SDK_DIR)mkexe.py $(NAME).bin $@ \
	    $$($(NM) $< | awk '$$3=="_start"{print "0x"$$1}') \
	    $$($(NM) $< | awk '$$3=="__global_pointer$$"{print "0x"$$1}') 0x80010000
	rm -f $(NAME).bin

clean:
	rm -f $(OBJS) $(NAME).elf $(NAME).map $(NAME).bin $(NAME).ps-exe

.PHONY: all clean
