
#include <stdio.h>
#include <stdarg.h>
#include <time.h>
#include <sys/stat.h>
#include <errno.h>

#include "core/utils/logger.h"

static const char *module_files[] =
{
    "main.log",
    "config.log",
    "validation.log",
    "engine.log",
    "cli.log",
    "server.log",
    "recovery.log",
    "ipc.log"
};

static const char *level_names[] =
{
    "DEBUG",
    "INFO",
    "WARNING",
    "ERROR"
};

static void write_log(
    const char *filepath,
    const char *timestamp,
    const char *level,
    const char *message
)
{
    FILE *file = fopen(filepath, "a");

    if (file == NULL)
    {
        perror("[IRUS] Logger: Failed to open log file");
        return;
    }

    fprintf(file, "[%s] [%s] %s\n",
            timestamp, level, message);

    fflush(file);
    fclose(file);
}

void irus_log(
    IRUSLogModule module,
    IRUSLogLevel level,
    const char *format,
    ...
)
{
    // Validate arguments
    if (module < IRUS_LOG_MAIN || module > IRUS_LOG_IPC ||
        level < IRUS_LOG_DEBUG || level > IRUS_LOG_ERROR ||
        format == NULL)
        return;

    // Create logs directory
    if (mkdir("logs", 0755) != 0 && errno != EEXIST)
    {
        perror("[IRUS] Logger: Failed to create logs directory");
        return;
    }

    // Generate timestamp
    time_t now = time(NULL);
    struct tm *local_time = localtime(&now);

    char timestamp[32];

    if (local_time != NULL)
    {
        strftime(timestamp, sizeof(timestamp),
                 "%Y-%m-%d %H:%M:%S", local_time);
    }
    else
    {
        snprintf(timestamp, sizeof(timestamp), "unknown-time");
    }

    // Format message
    char message[2048];

    va_list args;
    va_start(args, format);

    vsnprintf(message, sizeof(message), format, args);

    va_end(args);

    // Write to master log
    write_log(
        "logs/main.log",
        timestamp,
        level_names[level],
        message
    );

    // Write to module-specific log
    if (module != IRUS_LOG_MAIN)
    {
        char filepath[128];

        snprintf(
            filepath,
            sizeof(filepath),
            "logs/%s",
            module_files[module]
        );

        write_log(
            filepath,
            timestamp,
            level_names[level],
            message
        );
    }
}
