#ifndef IRUS_RESPONSE_HANDLER_H
#define IRUS_RESPONSE_HANDLER_H

#include <stddef.h>

#include "connection_manager.h"

int handle_response(
    const char *buffer,
    size_t length,
    IRUSStreamCallback callback,
    void *context
);

#endif