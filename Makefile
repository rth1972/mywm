CXX      ?= g++
CXXFLAGS ?= -std=c++17 -O2 -Wall
PREFIX   ?= /usr/local

INCS     := $(shell pkg-config --cflags freetype2)
LIBS     := -lX11 -lXft -lfontconfig $(shell pkg-config --libs freetype2)

TARGET   := mywm
MENU_BIN := mywm-menu
SRC      := main.cpp
MENU_SRC := mywm_menu.cpp
HDRS     := config.h font.h launcher.h blocks.h menu_ipc.h menu_socket.h

.PHONY: all clean install uninstall

all: $(TARGET) $(MENU_BIN)

$(TARGET): $(SRC) $(HDRS)
	$(CXX) $(CXXFLAGS) $(INCS) $(SRC) -o $(TARGET) $(LIBS)

$(MENU_BIN): $(MENU_SRC) menu_socket.h
	$(CXX) $(CXXFLAGS) $(MENU_SRC) -o $(MENU_BIN)

install: all
	install -Dm755 $(TARGET) $(DESTDIR)$(PREFIX)/bin/$(TARGET)
	install -Dm755 $(MENU_BIN) $(DESTDIR)$(PREFIX)/bin/$(MENU_BIN)

uninstall:
	rm -f $(DESTDIR)$(PREFIX)/bin/$(TARGET)
	rm -f $(DESTDIR)$(PREFIX)/bin/$(MENU_BIN)

clean:
	rm -f $(TARGET) $(MENU_BIN)

