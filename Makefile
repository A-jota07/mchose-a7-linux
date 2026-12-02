CC      = gcc
CFLAGS  = -O2 -Wall -Wextra $(shell pkg-config --cflags gtk+-3.0)
LDFLAGS = $(shell pkg-config --libs gtk+-3.0)

TARGET  = mchose-a7-control
SRCS    = src/main.c src/mchose_hid.c src/rapoo_hid.c src/rapoo_ui.c
HEADERS = src/mchose_hid.h src/rapoo_hid.h src/rapoo_ui.h
PREFIX ?= /usr/local

all: $(TARGET)

$(TARGET): $(SRCS) $(HEADERS)
	$(CC) $(CFLAGS) $(SRCS) -o $(TARGET) $(LDFLAGS)

udev:
	./install-udev.sh

install: $(TARGET)
	install -Dm755 $(TARGET) $(DESTDIR)$(PREFIX)/bin/$(TARGET)
	install -Dm644 assets/mchose_a7.png $(DESTDIR)$(PREFIX)/share/mchose-a7-control/assets/mchose_a7.png
	install -Dm644 assets/rapoo_mt760.png $(DESTDIR)$(PREFIX)/share/mchose-a7-control/assets/rapoo_mt760.png
	install -Dm644 assets/rapoo_ms_logo.png $(DESTDIR)$(PREFIX)/share/mchose-a7-control/assets/rapoo_ms_logo.png
	install -Dm644 assets/rapoo_ms_logo_back.png $(DESTDIR)$(PREFIX)/share/mchose-a7-control/assets/rapoo_ms_logo_back.png
	install -Dm644 udev/99-mchose-mouse.rules $(DESTDIR)/etc/udev/rules.d/99-mchose-mouse.rules
	install -Dm644 mchose-a7-control.desktop $(DESTDIR)$(PREFIX)/share/applications/mchose-a7-control.desktop

clean:
	rm -f $(TARGET) mchose-a7-control.exe

.PHONY: all udev install clean
