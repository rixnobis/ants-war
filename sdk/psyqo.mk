# Build fragment for a colony written in C++ against psyqo's header-only maths (FixedPoint, Vector,
# SoftMath). Include it from the colony Makefile with NAME and CXXSRCS set, and point NUGGET at a
# checkout of https://github.com/pcsx-redux/nugget (NUGGET=/path/to/nugget make).
#
# psyqo's Application/kernel framework assumes real PS1 hardware and is NOT used here: an ant has no
# GPU, no kernel and no BIOS. Only the freestanding maths headers and the one .cpp they need
# (soft-math) are compiled, and --gc-sections drops the parts that would pull in a trig table.
SDK_DIR := $(dir $(lastword $(MAKEFILE_LIST)))
NUGGET ?= $(SDK_DIR)../../../nugget
PREFIX ?= mipsel-none-elf
CC := $(PREFIX)-gcc
CXX := $(PREFIX)-g++
OBJCOPY := $(PREFIX)-objcopy
NM := $(PREFIX)-nm
ARCH := -march=mips1 -mabi=32 -EL -mno-abicalls -fno-pic -G0
INCS := -I$(SDK_DIR) -isystem $(NUGGET) -isystem $(NUGGET)/third_party/EASTL/include -isystem $(NUGGET)/third_party/EABase/include/Common
CXXFLAGS += $(ARCH) -std=c++20 -O2 -ffreestanding -nostdlib -fno-exceptions -fno-rtti -fno-threadsafe-statics \
            -ffunction-sections -fdata-sections -Wall -Wextra $(INCS)
CFLAGS += $(ARCH) -O2 -ffreestanding -nostdlib -fno-builtin -Wall -Wextra -I$(SDK_DIR)
LDFLAGS += $(ARCH) -nostdlib -ffreestanding -Wl,-T,$(SDK_DIR)ants.ld -Wl,--gc-sections -Wl,--no-warn-rwx-segments
OBJS := $(CXXSRCS:.cpp=.o) psyqo-soft-math.o sdklib.o sdkcrt0.o

all: check $(NAME).ps-exe

check:
	@test -f "$(NUGGET)/psyqo/soft-math.hh" || { \
	  echo "nugget not found at $(NUGGET). Clone https://github.com/pcsx-redux/nugget and pass NUGGET=<path>." >&2; exit 1; }

%.o: %.cpp $(SDK_DIR)ants.h Makefile
	$(CXX) $(CXXFLAGS) -c -o $@ $<

psyqo-soft-math.o: $(NUGGET)/psyqo/src/soft-math.cpp
	$(CXX) $(CXXFLAGS) -c -o $@ $<

sdklib.o: $(SDK_DIR)lib.c
	$(CC) $(CFLAGS) -c -o $@ $<

sdkcrt0.o: $(SDK_DIR)crt0.s
	$(CC) $(ARCH) -c -o $@ $<

$(NAME).elf: $(OBJS) $(SDK_DIR)ants.ld
	$(CXX) $(LDFLAGS) -o $@ $(OBJS) -Wl,-Map,$(NAME).map

$(NAME).ps-exe: $(NAME).elf
	$(OBJCOPY) -O binary $< $(NAME).bin
	python3 $(SDK_DIR)mkexe.py $(NAME).bin $@ \
	    $$($(NM) $< | awk '$$3=="_start"{print "0x"$$1}') \
	    $$($(NM) $< | awk '$$3=="__global_pointer$$"{print "0x"$$1}') 0x80010000
	rm -f $(NAME).bin

clean:
	rm -f $(OBJS) $(NAME).elf $(NAME).map $(NAME).bin $(NAME).ps-exe

.PHONY: all clean check
