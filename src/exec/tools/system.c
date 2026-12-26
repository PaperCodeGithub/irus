#include "system.h"

#include <time.h>
#include <unistd.h>

int get_current_time(char *result, size_t result_size)
{
    if (result == NULL || result_size == 0)
        return -1;

    time_t current_time = time(NULL);

    struct tm *local_time = localtime(&current_time);

    if (local_time == NULL)
        return -1;

    if (strftime(
            result,
            result_size,
            "%Y-%m-%d %H:%M:%S",
            local_time
        ) == 0)
        return -1;

    return 0;
}