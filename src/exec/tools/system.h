#ifndef SYSTEM_H
#define SYSTEM_H

#include <cjson/cJSON.h>
#include <stddef.h>

int get_current_time(char *result, size_t result_size);
int execute_shell_command(
    const cJSON *arguments,
    char *result,
    size_t result_size
);
#endif