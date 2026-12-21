#ifndef IRUS_LOGGER_H
#define IRUS_LOGGER_H

typedef enum
{
    IRUS_LOG_MAIN,
    IRUS_LOG_CONFIG,
    IRUS_LOG_VALIDATION,
    IRUS_LOG_ENGINE,
    IRUS_LOG_CLI,
    IRUS_LOG_SERVER,
    IRUS_LOG_RECOVERY,
    IRUS_LOG_IPC
} IRUSLogModule;

typedef enum
{
    IRUS_LOG_DEBUG,
    IRUS_LOG_INFO,
    IRUS_LOG_WARNING,
    IRUS_LOG_ERROR
} IRUSLogLevel;

void irus_log(
    IRUSLogModule module,
    IRUSLogLevel level,
    const char *format,
    ...
);

#endif
