CC=gcc
CFLAGS=-Wall -Wextra -O2
all: mqtt_publisher
mqtt_publisher: publisher.c
	$(CC) $(CFLAGS) publisher.c -o mqtt_publisher
clean:
	rm -f mqtt_publisher
.PHONY: all clean
