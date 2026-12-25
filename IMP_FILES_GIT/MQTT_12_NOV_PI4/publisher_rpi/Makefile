CC = gcc

CFLAGS = -Wall -Wextra -std=c11 -O2

LIBS = -lmosquitto

TARGET = mqtt_publisher

all:
	$(CC) $(CFLAGS) src/publisher.c -o $(TARGET) $(LIBS)

clean:
	rm -f $(TARGET)
