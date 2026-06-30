# anki-r36s — SDL3 Anki flashcard reviewer
#
# Host (macOS/Linux) build:   make
# Run:                        make run
# Cross builds for the R36S live in port/ (see port/README).

CC      ?= cc
BUILD   ?= build
BIN     := $(BUILD)/anki

# Homebrew keeps the sdl3/sdl3_ttf/sdl3_mixer .pc files here on Apple Silicon.
# sdl3-ttf pulls in freetype2, whose .pc lists bzip2 as a private requirement;
# Homebrew ships that stub under an OS-version-specific dir, so add the one
# matching this macOS. Both extra entries are empty/ignored on Linux.
BREW_SYSPC := $(shell ls -d /opt/homebrew/Library/Homebrew/os/mac/pkgconfig/$$(sw_vers -productVersion 2>/dev/null | cut -d. -f1) 2>/dev/null)
SDL_PC_PATH := /opt/homebrew/lib/pkgconfig:$(BREW_SYSPC):$(PKG_CONFIG_PATH)

SDL_CFLAGS := $(shell PKG_CONFIG_PATH="$(SDL_PC_PATH)" pkg-config --cflags sdl3 sdl3-ttf sdl3-mixer 2>/dev/null)
SDL_LIBS   := $(shell PKG_CONFIG_PATH="$(SDL_PC_PATH)" pkg-config --libs   sdl3 sdl3-ttf sdl3-mixer 2>/dev/null)

# Fallback if pkg-config can't find the modules.
ifeq ($(strip $(SDL_LIBS)),)
SDL_LIBS   := -lSDL3 -lSDL3_ttf -lSDL3_mixer
endif

# libcurl: prefer pkg-config, then curl-config, else assume system -lcurl.
CURL_CFLAGS := $(shell pkg-config --cflags libcurl 2>/dev/null)
CURL_LIBS   := $(shell pkg-config --libs   libcurl 2>/dev/null)
ifeq ($(strip $(CURL_LIBS)),)
CURL_CFLAGS := $(shell curl-config --cflags 2>/dev/null)
CURL_LIBS   := $(shell curl-config --libs 2>/dev/null)
endif
ifeq ($(strip $(CURL_LIBS)),)
CURL_LIBS   := -lcurl
endif

WARN    := -Wall -Wextra -Wno-unused-parameter
CFLAGS  ?= -O2 -g
CFLAGS  += $(WARN) -Ithird_party $(SDL_CFLAGS) $(CURL_CFLAGS)
LDFLAGS +=
LIBS    := $(SDL_LIBS) $(CURL_LIBS) -lm

UNAME := $(shell uname -s)
ifeq ($(UNAME),Linux)
LIBS += -lpthread -ldl
endif

# sqlite tuning: trim features we don't need to keep the binary lean.
SQLITE_FLAGS := -DSQLITE_OMIT_LOAD_EXTENSION -DSQLITE_THREADSAFE=0 \
                -DSQLITE_DEFAULT_MEMSTATUS=0 -DSQLITE_OMIT_DEPRECATED

APP_SRC := src/main.c src/apkg.c src/template.c src/sched.c src/net.c src/ankiweb.c
TP_SRC  := third_party/sqlite3.c third_party/miniz.c third_party/cJSON.c

APP_OBJ := $(patsubst src/%.c,$(BUILD)/%.o,$(APP_SRC))
TP_OBJ  := $(patsubst third_party/%.c,$(BUILD)/tp_%.o,$(TP_SRC))

.PHONY: all run clean

all: $(BIN)

$(BIN): $(APP_OBJ) $(TP_OBJ)
	$(CC) $(LDFLAGS) -o $@ $^ $(LIBS)

$(BUILD)/%.o: src/%.c | $(BUILD)
	$(CC) $(CFLAGS) -c -o $@ $<

# third-party C compiled without our strict warnings
$(BUILD)/tp_sqlite3.o: third_party/sqlite3.c | $(BUILD)
	$(CC) -O2 -Ithird_party $(SQLITE_FLAGS) -c -o $@ $<
$(BUILD)/tp_miniz.o: third_party/miniz.c | $(BUILD)
	$(CC) -O2 -Ithird_party -c -o $@ $<
$(BUILD)/tp_cJSON.o: third_party/cJSON.c | $(BUILD)
	$(CC) -O2 -Ithird_party -c -o $@ $<

$(BUILD):
	mkdir -p $(BUILD)

run: $(BIN)
	./$(BIN) Japanese_Hiragana.apkg

# Headless test: links the app modules (minus main) against a test driver.
TEST_BIN := $(BUILD)/test_sched
TEST_DEPS := $(BUILD)/apkg.o $(BUILD)/template.o $(BUILD)/sched.o \
             $(BUILD)/net.o $(BUILD)/ankiweb.o $(TP_OBJ)
test: $(TEST_DEPS) | $(BUILD)
	$(CC) $(CFLAGS) -c -o $(BUILD)/test_sched.o tests/test_sched.c
	$(CC) $(LDFLAGS) -o $(TEST_BIN) $(BUILD)/test_sched.o $(TEST_DEPS) $(LIBS)
	./$(TEST_BIN)

clean:
	rm -rf $(BUILD)
