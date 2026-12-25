CC := gcc
CFLAGS := -Wall -Wextra -Iinclude -std=gnu11
TARGET := build/rs485_modbus_master
SOURCES := src/main.c src/modbus_master.c src/modbus_crc.c src/rs485_uart.c src/server_scheduler.c

.PHONY: all clean
all: $(TARGET)

$(TARGET): $(SOURCES) | build
	$(CC) $(CFLAGS) $(SOURCES) -o $(TARGET)

build:
	mkdir -p build

clean:
	rm -f $(TARGET)
