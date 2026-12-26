#include "tool_manager.h"
#include "tools/system.h"

#include <stdio.h>
#include <string.h>


int execute_tool(
    const char *name,
    const cJSON *arguments,
    char *result,
    size_t result_size
)
{
    (void) arguments;

    if (name == NULL || result == NULL || result_size == 0)
        return -1;

    if (strcmp(name, "get_current_time") == 0)
        return get_current_time(result, result_size);

    if (strcmp(name, "execute_shell_command") == 0)
        return execute_shell_command(arguments, result, result_size);

    snprintf(result, result_size, "Unknown tool: %s", name);

    return -1;
}