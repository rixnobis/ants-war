COLONIES := forager raider

all: $(COLONIES)

$(COLONIES):
	$(MAKE) -C colonies/$@

clean:
	for c in $(COLONIES); do $(MAKE) -C colonies/$$c clean; done

.PHONY: all clean $(COLONIES)
