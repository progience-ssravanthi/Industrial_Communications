CC ?= gcc

CFLAGS ?= -Wall -Wextra -Wpedantic -O2
PKG_CFLAGS := $(shell pkg-config --cflags libmodbus 2>/dev/null)
LDLIBS := $(shell pkg-config --libs libmodbus 2>/dev/null || echo -lmodbus)

TARGET := build/modbus_uart_master

SOURCES := src/main.c src/modbus_master.c
OBJECTS := $(patsubst src/%.c,build/%.o,$(SOURCES))

INCLUDES := -Iinclude

.PHONY: all clean

all: $(TARGET)

$(TARGET): $(OBJECTS)
	$(CC) $(CFLAGS) -o $@ $^ $(LDLIBS)

build/%.o: src/%.c
	$(CC) $(CFLAGS) $(PKG_CFLAGS) $(INCLUDES) -c $< -o $@

clean:
	rm -f $(OBJECTS) $(TARGET)
