#ifndef CONNECTION_MANAGER
#define CONNECTION_MANAGER

#include <unistd.h>
#include <arpa/inet.h>


int connect_to_server(const char *addr, int port);
char* send_message(const char *message);
void close_connection(void) ;


#endif