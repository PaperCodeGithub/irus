#include "connection_manager.h"
#include <stdlib.h>
#include <string.h>

static int client_sock = -1;

int connect_to_server(const char *addr, int port) {
    struct sockaddr_in serv_addr;

    client_sock = socket(AF_INET, SOCK_STREAM, 0);
    if (client_sock < 0) {
        return -1;
    }

    memset(&serv_addr, 0, sizeof(serv_addr));
    serv_addr.sin_family = AF_INET;
    serv_addr.sin_port = htons(port);

    if (inet_pton(AF_INET, addr, &serv_addr.sin_addr) <= 0) {
        close(client_sock);
        client_sock = -1;
        return -1;
    }

    if (connect(client_sock, (struct sockaddr *)&serv_addr, sizeof(serv_addr)) < 0) {
        close(client_sock);
        client_sock = -1;
        return -1;
    }

    return 0; // Success
}

char* send_message(const char *message) {
    if (client_sock < 0) {
        return NULL;
    }

    char *buffer = calloc(5024, sizeof(char));
    if (!buffer) {
        return NULL;
    }

    if (send(client_sock, message, strlen(message), 0) < 0) {
        free(buffer);
        return NULL;
    }

    ssize_t bytes_read = read(client_sock, buffer, 1023);
    if (bytes_read < 0) {
        free(buffer);
        return NULL;
    }

    return buffer;
}

void close_connection(void) {
    if (client_sock >= 0) {
        close(client_sock);
        client_sock = -1;
    }
}
