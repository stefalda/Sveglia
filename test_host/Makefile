# Test host-side (nessuna ESP-IDF richiesta).
CC ?= cc
CFLAGS ?= -std=c11 -O1 -g -Wall -Wextra -Werror -I../components/alarm/include -I../components/settings/include
SRC := test_alarm_core.c ../components/alarm/rv_alarm_core.c ../components/settings/rv_night.c
BIN := build/test_alarm_core

.PHONY: all run clean

all: $(BIN)

$(BIN): $(SRC)
	@mkdir -p build
	$(CC) $(CFLAGS) $(SRC) -o $(BIN)

run: $(BIN)
	./$(BIN)

clean:
	rm -rf build
