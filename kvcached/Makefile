CC      ?= gcc
CFLAGS  ?= -O2 -g -Wall -Wextra -std=c11 -D_GNU_SOURCE
CFLAGS  += -MMD -MP
LDFLAGS ?=

SRC := $(wildcard src/*.c)
OBJ := $(patsubst src/%.c,build/%.o,$(SRC))
DEP := $(OBJ:.o=.d)
BIN := build/kvcached

all: $(BIN)

-include $(DEP)

build:
	mkdir -p build

build/%.o: src/%.c | build
	$(CC) $(CFLAGS) -Isrc -c $< -o $@

$(BIN): $(OBJ)
	$(CC) $(CFLAGS) -o $@ $(OBJ) $(LDFLAGS)

clean:
	rm -rf build

.PHONY: all clean
