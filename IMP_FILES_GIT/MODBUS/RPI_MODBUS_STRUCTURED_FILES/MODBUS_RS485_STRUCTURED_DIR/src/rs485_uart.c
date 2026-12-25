#include <stdio.h>
#include <fcntl.h>
#include <unistd.h>
#include <termios.h>
#include "device_config.h"
#include "rs485_uart.h"

/* Initialize the Raspberry Pi serial interface used by the RS485 transceiver. */
int uart_init(void)
{
    int fd = open(UART_PORT, O_RDWR | O_NOCTTY);
    if (fd < 0) { perror("UART open failed"); return -1; }
    struct termios options;
    if (tcgetattr(fd, &options) < 0) { perror("tcgetattr failed"); close(fd); return -1; }
    cfmakeraw(&options);
    cfsetispeed(&options, B9600);
    cfsetospeed(&options, B9600);
    options.c_cflag &= ~(CSIZE | PARODD | CSTOPB);
    options.c_cflag |= CS8 | CLOCAL | CREAD | PARENB;
#ifdef CRTSCTS
    options.c_cflag &= ~CRTSCTS;
#endif
    options.c_cc[VMIN] = 0;
    options.c_cc[VTIME] = 0;
    if (tcsetattr(fd, TCSANOW, &options) < 0) { perror("UART configuration failed"); close(fd); return -1; }
    tcflush(fd, TCIOFLUSH);
    printf("UART initialized: %s\n", UART_PORT);
    return fd;
}
