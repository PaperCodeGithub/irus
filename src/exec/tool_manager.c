
#include "tool_manager.h"
#include "tools/system.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int execute_tool(
    const char *name,
    const cJSON *arguments,
    char **result
)
{
    if (name == NULL || result == NULL)
        return -1;

    *result = NULL;

    if (strcmp(name, "get_current_time") == 0)
    {
        char buffer[32];

        if (get_current_time(buffer, sizeof(buffer)) != 0)
            return -1;

        *result = malloc(strlen(buffer) + 1);

        if (*result == NULL)
            return -1;

        strcpy(*result, buffer);

        return 0;
    }

    if (strcmp(name, "execute_shell_command") == 0)
        return execute_shell_command(arguments, result);

    *result = malloc(strlen(name) + 32);

    if (*result == NULL)
        return -1;

    snprintf(*result, strlen(name) + 32, "Unknown tool: %s", name);

    return -1;
}
