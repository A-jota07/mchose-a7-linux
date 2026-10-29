CC      = gcc
CFLAGS  = -O2 -Wall -Wextra $(shell pkg-config --cflags gtk+-3.0)
LDFLAGS = $(shell pkg-config --libs gtk+-3.0)

TARGET  = mchose-a7-control
SRCS    = src/main.c src/mchose_hid.c
PREFIX ?= /usr/local

all: $(TARGET)

$(TARGET): $(SRCS) src/mchose_hid.h
	$(CC) $(CFLAGS) $(SRCS) -o $(TARGET) $(LDFLAGS)

udev:
	./install-udev.sh

install: $(TARGET)
	install -Dm755 $(TARGET) $(DESTDIR)$(PREFIX)/bin/$(TARGET)
	install -Dm644 udev/99-mchose-mouse.rules $(DESTDIR)/etc/udev/rules.d/99-mchose-mouse.rules
	install -Dm644 mchose-a7-control.desktop $(DESTDIR)$(PREFIX)/share/applications/mchose-a7-control.desktop

clean:
	rm -f $(TARGET) mchose-a7-control.exe

.PHONY: all udev install clean
