
#include "tool_manager.h"
#include "tools/system.h"
#include "tools/mcp.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int serialize_mcp_result(cJSON *response, char **result)
{
    if (response == NULL)
        return -1;

    *result = cJSON_PrintUnformatted(response);
    cJSON_Delete(response);

    return *result != NULL ? 0 : -1;
}

int execute_tool(
    const char *name,
    const cJSON *arguments,
    char **result
)
{
    if (name == NULL || result == NULL)
        return -1;

    *result = NULL;

    /* Native tool: current time */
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

    /* Native tool: shell command */
    if (strcmp(name, "execute_shell_command") == 0)
        return execute_shell_command(arguments, result);

    /* MCP tool: discover available servers */
    if (strcmp(name, "discover_mcp") == 0)
    {
        return serialize_mcp_result(
            discover_mcp(),
            result
        );
    }

    /* MCP tool: retrieve tools from a server */
    if (strcmp(name, "get_mcp_tools") == 0)
    {
        const cJSON *server = cJSON_GetObjectItemCaseSensitive(
            arguments,
            "server"
        );

        if (!cJSON_IsString(server) || server->valuestring == NULL)
            return -1;

        return serialize_mcp_result(
            get_mcp_tools(server->valuestring),
            result
        );
    }

    /* Dynamically discovered MCP tools */
    cJSON *mcp_response = execute_mcp_tool(name, arguments);

    if (mcp_response != NULL)
        return serialize_mcp_result(mcp_response, result);

    /* Unknown tool */
    *result = malloc(strlen(name) + 32);

    if (*result == NULL)
        return -1;

    snprintf(
        *result,
        strlen(name) + 32,
        "Unknown tool: %s",
        name
    );

    return -1;
}
