CC ?= cc
PKG_CONFIG ?= pkg-config
PREFIX ?= /usr/local
DATADIR ?= $(PREFIX)/share/marvo-kg901
HIDAPI_PKG ?= $(shell $(PKG_CONFIG) --exists hidapi-hidraw && echo hidapi-hidraw || echo hidapi)
PKGS = gtk+-3.0 libxml-2.0 $(HIDAPI_PKG)
CPPFLAGS += -Isrc -DDATA_DIR=\"$(DATADIR)\" $(shell $(PKG_CONFIG) --cflags $(PKGS))
CFLAGS ?= -O2 -g
CFLAGS += -std=c11 -D_GNU_SOURCE -Wall -Wextra -Wformat=2 -Wshadow
LDLIBS += $(shell $(PKG_CONFIG) --libs $(PKGS))
SOURCES = src/main.c src/device.c src/profile.c src/keyboard.c
OBJECTS = $(SOURCES:.c=.o)
TARGET = marvo-kg901
DATA_DIR_STAMP = .data-dir-$(subst /,_,$(DATADIR))

.PHONY: all clean install uninstall test check-deps
all: $(TARGET)

check-deps:
	@$(PKG_CONFIG) --exists $(PKGS) || { echo "Missing development dependencies. Install libgtk-3-dev libhidapi-dev libxml2-dev pkg-config." >&2; exit 1; }

$(DATA_DIR_STAMP):
	rm -f .data-dir-*
	touch $@

$(OBJECTS): $(DATA_DIR_STAMP)

$(TARGET): check-deps $(OBJECTS)
	$(CC) $(LDFLAGS) -o $@ $(OBJECTS) $(LDLIBS)

src/%.o: src/%.c
	$(CC) $(CPPFLAGS) $(CFLAGS) -c -o $@ $<

test: $(TARGET)
	./$(TARGET) --version
	./$(TARGET) --validate-data

install: $(TARGET)
	install -Dm755 $(TARGET) $(DESTDIR)$(PREFIX)/bin/$(TARGET)
	install -d $(DESTDIR)$(DATADIR)
	install -m644 data/positions.xml data/vendor-config.xml data/ledeffect-default.xml data/macro-default.xml data/record-default.xml data/sidemodel-default.xml data/img_keboard_demo.png data/img_keboard_normal.png data/img_keboard_checked.png data/img_keboard_floating.png $(DESTDIR)$(DATADIR)/
	install -d $(DESTDIR)$(DATADIR)/vendor-original
	install -m644 data/vendor-original/*.xml data/vendor-original/INVENTORY.tsv $(DESTDIR)$(DATADIR)/vendor-original/
	install -d $(DESTDIR)$(PREFIX)/share/doc/marvo-kg901
	install -m644 README.md docs/vendor-xml-format.md $(DESTDIR)$(PREFIX)/share/doc/marvo-kg901/
	install -Dm644 udev/70-marvo-kg901.rules $(DESTDIR)/etc/udev/rules.d/70-marvo-kg901.rules

uninstall:
	rm -f $(DESTDIR)$(PREFIX)/bin/$(TARGET)
	rm -rf $(DESTDIR)$(DATADIR)
	rm -rf $(DESTDIR)$(PREFIX)/share/doc/marvo-kg901
	rm -f $(DESTDIR)/etc/udev/rules.d/70-marvo-kg901.rules

clean:
	rm -f $(OBJECTS) $(TARGET) .data-dir-*
