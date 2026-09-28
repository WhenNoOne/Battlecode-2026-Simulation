CXX ?= g++
CXXFLAGS ?= -std=c++17 -O2 -Wall -Wextra -Iinclude
SDL_CFLAGS := $(shell sdl2-config --cflags)
SDL_LIBS := $(shell sdl2-config --libs)

SRC_CORE = src/mapgen.cpp src/engine.cpp src/bot.cpp
SRC_UI = src/sdl_ui.cpp src/main.cpp

.PHONY: all clean test

all: bin/battlecode

bin:
	mkdir -p bin

bin/battlecode: $(SRC_CORE) $(SRC_UI) | bin
	$(CXX) $(CXXFLAGS) $(SDL_CFLAGS) $(SRC_CORE) $(SRC_UI) -o $@ $(SDL_LIBS)

bin/test_headless: $(SRC_CORE) src/test_headless.cpp | bin
	$(CXX) $(CXXFLAGS) $(SRC_CORE) src/test_headless.cpp -o $@

test: bin/test_headless
	./bin/test_headless

clean:
	rm -rf bin
