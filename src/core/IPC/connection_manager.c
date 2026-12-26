
#include "connection_manager.h"
#include "response_handler.h"

#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdio.h>

#include <unistd.h>
#include <sys/socket.h>
#include <arpa/inet.h>


#define IRUS_MAX_FRAME_SIZE (1024 * 1024)

static int client_sock = -1;


static int recv_all(int sock, void *buffer, size_t length)
{
    size_t total = 0;
    char *ptr = buffer;

    while (total < length)
    {
        ssize_t received = recv(
            sock,
            ptr + total,
            length - total,
            0
        );

        if (received <= 0)
            return -1;

        total += (size_t)received;
    }

    return 0;
}


static int send_all(int sock, const void *buffer, size_t length)
{
    size_t total = 0;
    const char *ptr = buffer;

    while (total < length)
    {
        ssize_t sent = send(
            sock,
            ptr + total,
            length - total,
            0
        );

        if (sent <= 0)
            return -1;

        total += (size_t)sent;
    }

    return 0;
}


int connect_to_server(const char *address, int port)
{
    if (address == NULL || port < 1 || port > 65535)
        return -1;

    close_connection();

    struct sockaddr_in server_address = {0};

    client_sock = socket(AF_INET, SOCK_STREAM, 0);

    if (client_sock < 0)
        return -1;

    server_address.sin_family = AF_INET;
    server_address.sin_port = htons((uint16_t)port);

    if (inet_pton(AF_INET, address, &server_address.sin_addr) != 1)
    {
        close_connection();
        return -1;
    }

    if (connect(
            client_sock,
            (struct sockaddr *)&server_address,
            sizeof(server_address)
        ) < 0)
    {
        close_connection();
        return -1;
    }

    return 0;
}


int send_message(const char *message, IRUSStreamCallback callback, void *context)
{
    if (client_sock < 0 || message == NULL || callback == NULL)
        return -1;

    size_t message_length = strlen(message);

    if (message_length > UINT32_MAX)
        return -1;

    uint32_t net_length = htonl((uint32_t)message_length);

    if (send_all(client_sock, &net_length, sizeof(net_length)) < 0)
        return -1;

    if (send_all(client_sock, message, message_length) < 0)
        return -1;

    while (1)
    {
        uint32_t net_frame_length = 0;

        if (recv_all(
                client_sock,
                &net_frame_length,
                sizeof(net_frame_length)
            ) < 0)
            return -1;

        uint32_t frame_length = ntohl(net_frame_length);

        if (frame_length == 0)
            break;

        if (frame_length > IRUS_MAX_FRAME_SIZE)
            return -1;

        char *buffer = malloc(frame_length);

        if (buffer == NULL)
            return -1;

        if (recv_all(client_sock, buffer, frame_length) < 0)
        {
            free(buffer);
            return -1;
        }

        
        int result = handle_response(buffer, frame_length, callback, context);

        free(buffer);
        
        if (result == 1)
            break;
        
        if (result < 0)
            return -1;

    }

    return 0;
}


void close_connection(void)
{
    if (client_sock >= 0)
    {
        close(client_sock);
        client_sock = -1;
    }
}


int send_event(const char *event)
{
    if (client_sock < 0 || event == NULL)
        return -1;

    uint32_t length = (uint32_t)strlen(event);
    uint32_t net_length = htonl(length);

    if (send_all(client_sock, &net_length, sizeof(net_length)) < 0)
        return -1;

    if (send_all(client_sock, event, length) < 0)
        return -1;

    return 0;
}