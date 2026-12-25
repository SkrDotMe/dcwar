CC      ?= cc
CFLAGS  ?= -O2 -g
WARN     = -std=c11 -Wall -Wextra -Wshadow
HARD     = -D_FORTIFY_SOURCE=2 -fstack-protector-strong -fPIE
PREFIX  ?= /usr/local
OBJ      = $(patsubst src/%.c,build/%.o,$(wildcard src/*.c))

dcwar: $(OBJ)
	$(CC) $(CFLAGS) -pie -o $@ $(OBJ) -lm

build/%.o: src/%.c $(wildcard src/*.h) | build
	$(CC) $(CFLAGS) $(WARN) $(HARD) -c $< -o $@

build:
	mkdir -p build

debug:
	$(MAKE) clean
	$(MAKE) CFLAGS="-O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer" HARD=-fPIE

install: dcwar
	install -d $(DESTDIR)$(PREFIX)/bin
	install -m 755 dcwar $(DESTDIR)$(PREFIX)/bin/dcwar

uninstall:
	rm -f $(DESTDIR)$(PREFIX)/bin/dcwar

clean:
	rm -rf build
	rm -f dcwar

.PHONY: debug install uninstall clean
