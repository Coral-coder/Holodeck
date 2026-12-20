CC ?= cc
PKGS = sdl2 SDL2_ttf libcjson libqrencode libavformat libavcodec libswscale libswresample libavutil glesv2
CFLAGS ?= -O2 -g
override CFLAGS += -std=gnu11 -Wall -Wno-unused-function -Wno-misleading-indentation $(shell pkg-config --cflags $(PKGS))
LDLIBS = $(shell pkg-config --libs $(PKGS)) -lm -lpthread
SRC = src/main.c src/gl.c src/config.c src/text.c src/fx.c src/tree.c src/flakes.c src/fireworks.c src/video.c src/theme.c src/stb.c
PREFIX ?= /usr

holodeck: $(SRC) src/*.h
	$(CC) $(CFLAGS) -o $@ $(SRC) $(LDLIBS)

install: holodeck
	install -D -m 755 holodeck $(DESTDIR)$(PREFIX)/bin/holodeck

clean:
	rm -f holodeck
