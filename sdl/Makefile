# SDL3 version of the game, for Linux (and other systems with SDL3).
# The MS-DOS build is in msdos/.
#
#   make            build/GAME
#   make clean
#
# Needs SDL3 (pkg-config sdl3), or SDL3_PREFIX=/path/to/sdl3.

GAME     ?= minesweeper
CXX      ?= g++
BUILD    := build
ifdef SDL3_PREFIX
SDL_CFLAGS := -I$(SDL3_PREFIX)/include
SDL_LIBS   := $(SDL3_PREFIX)/lib/libSDL3.a -lm -lpthread -ldl
else
SDL_CFLAGS := $(shell pkg-config --cflags sdl3)
SDL_LIBS   := $(shell pkg-config --libs sdl3)
endif
CXXFLAGS ?= -O2
CXXFLAGS += -std=c++17 -Wall -Wextra $(SDL_CFLAGS)

SRCS := $(GAME).cpp appbase.cpp gfx.cpp ui.cpp video.cpp $(EXTRA_SRCS)
OBJS := $(addprefix $(BUILD)/,$(notdir $(SRCS:.cpp=.o)))
vpath %.cpp $(sort $(dir $(SRCS)))

all: $(BUILD)/$(GAME)

$(BUILD)/%.o: %.cpp
	@mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) $(EXTRA_CFLAGS) -MMD -MP -c $< -o $@

$(BUILD)/$(GAME): $(OBJS)
	$(CXX) $^ -o $@ $(SDL_LIBS)

-include $(wildcard $(BUILD)/*.d)

clean:
	rm -rf $(BUILD)

.PHONY: all clean
