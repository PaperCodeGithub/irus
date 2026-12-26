
#ifndef IRUS_CONNECTION_MANAGER_H
#define IRUS_CONNECTION_MANAGER_H

#include <stddef.h>

typedef void (*IRUSStreamCallback)(
    const char *chunk,
    size_t length,
    void *context
);

int connect_to_server(const char *address, int port);

int send_message(
    const char *message,
    IRUSStreamCallback callback,
    void *context
);

int send_event(const char *event);

void close_connection(void);

#endif
