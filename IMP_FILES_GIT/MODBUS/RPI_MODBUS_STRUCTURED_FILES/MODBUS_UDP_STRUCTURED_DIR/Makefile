CC ?= gcc

CFLAGS ?= -Wall -Wextra -Wpedantic -O2

TARGET := build/modbus_udp_client

SOURCES := src/main.c src/udp_client.c src/modbus_crc.c
OBJECTS := $(patsubst src/%.c,build/%.o,$(SOURCES))

INCLUDES := -Iinclude

.PHONY: all clean

all: $(TARGET)

$(TARGET): $(OBJECTS)
	$(CC) $(CFLAGS) -o $@ $^

build/%.o: src/%.c
	$(CC) $(CFLAGS) $(INCLUDES) -c $< -o $@

clean:
	rm -f $(OBJECTS) $(TARGET)
