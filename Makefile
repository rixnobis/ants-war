# Sample colonies. forager, raider and scout are C and need only a mipsel-none-elf GCC.
# guardian is C++ against psyqo's maths and needs a nugget checkout: NUGGET=/path/to/nugget make guardian
# (or set NUGGET and run `make all-colonies`). See colonies/guardian and sdk/psyqo.mk.
COLONIES := forager raider scout

all: $(COLONIES)

$(COLONIES):
	$(MAKE) -C colonies/$@

guardian:
	$(MAKE) -C colonies/guardian

all-colonies: $(COLONIES) guardian

community:
	for c in community/*/; do $(MAKE) -C $$c || exit 1; done

clean:
	for c in colonies/*/ community/*/ tests/idle; do $(MAKE) -C $$c clean; done

.PHONY: all all-colonies clean community guardian $(COLONIES)
