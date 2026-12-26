#ifndef IRUS_SYSTEM_H
#define IRUS_SYSTEM_H

#include <stddef.h>
#include <cjson/cJSON.h>

int get_current_time(char *result, size_t result_size);

int execute_shell_command(
    const cJSON *arguments,
    char **result
);

int shell_command_requires_approval(const char *command);

void approve_next_shell_command(void);

#endif