
#ifndef CORE_UTILS_FORMATTER_H
#define CORE_UTILS_FORMATTER_H

#include <stddef.h>

typedef struct IRUSFormatter IRUSFormatter;

typedef void (*IRUSFormatCallback)(
    const char *output,
    size_t length,
    void *context
);

/* Existing complete-response formatter */
char *format_llm_output(const char *raw);

/* Streaming formatter */
IRUSFormatter *formatter_create(
    IRUSFormatCallback callback,
    void *context
);

int formatter_write(
    IRUSFormatter *formatter,
    const char *chunk,
    size_t length
);

int formatter_finish(IRUSFormatter *formatter);

void formatter_destroy(IRUSFormatter *formatter);

#endif
