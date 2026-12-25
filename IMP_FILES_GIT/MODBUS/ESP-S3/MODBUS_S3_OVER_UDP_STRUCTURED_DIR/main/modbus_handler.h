#ifndef MODBUS_HANDLER_H
#define MODBUS_HANDLER_H
#include <stdint.h>
#include <sys/socket.h>
#include <netinet/in.h>
void modbus_process_request(int sock,const uint8_t *request,int request_length,
 const struct sockaddr_in *client_address,socklen_t address_length);
#endif
