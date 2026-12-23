CXX ?= g++
CXXFLAGS ?= -std=c++20 -O3 -Wall -Wextra -Iinclude -pthread
SDL_CFLAGS := $(shell sdl2-config --cflags)
SDL_LIBS := $(shell sdl2-config --libs)

SRC_CORE = src/mapgen.cpp src/engine.cpp src/bot.cpp src/mapfile.cpp
SRC_FLOCK = $(wildcard src/flock/*.cpp) src/flock_adapter.cpp
SRC_UI = src/sdl_ui.cpp src/main.cpp
SRC_TRAIN = src/evolution.cpp src/train_main.cpp

.PHONY: all clean test

all: bin/battlecode bin/train

bin:
	mkdir -p bin

bin/battlecode: $(SRC_CORE) $(SRC_FLOCK) $(SRC_UI) | bin
	$(CXX) $(CXXFLAGS) $(SDL_CFLAGS) $(SRC_CORE) $(SRC_FLOCK) $(SRC_UI) -o $@ $(SDL_LIBS)

bin/train: $(SRC_CORE) $(SRC_FLOCK) $(SRC_TRAIN) | bin
	$(CXX) $(CXXFLAGS) $(SRC_CORE) $(SRC_FLOCK) $(SRC_TRAIN) -o $@

bin/test_headless: $(SRC_CORE) src/test_headless.cpp | bin
	$(CXX) $(CXXFLAGS) $(SRC_CORE) src/test_headless.cpp -o $@

bin/test_flock: $(SRC_CORE) $(SRC_FLOCK) src/test_flock.cpp | bin
	$(CXX) $(CXXFLAGS) $(SRC_CORE) $(SRC_FLOCK) src/test_flock.cpp -o $@

bin/test_rules: $(SRC_CORE) src/test_rules.cpp | bin
	$(CXX) $(CXXFLAGS) $(SRC_CORE) src/test_rules.cpp -o $@

bin/test_io: $(SRC_CORE) src/test_io.cpp | bin
	$(CXX) $(CXXFLAGS) $(SRC_CORE) src/test_io.cpp -o $@

bin/test_memory: $(SRC_CORE) src/test_memory.cpp | bin
	$(CXX) $(CXXFLAGS) $(SRC_CORE) src/test_memory.cpp -o $@

test: bin/test_io bin/test_rules bin/test_headless bin/test_memory bin/test_flock
	./bin/test_io
	./bin/test_rules
	./bin/test_headless
	./bin/test_memory
	./bin/test_flock

clean:
	rm -rf bin
