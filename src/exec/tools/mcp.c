#include "mcp.h"

cJSON *discover_mcp(void)
{
    return mcp_engine_get_server_info();
}

cJSON *get_mcp_tools(const char *server_name)
{
    if (server_name == NULL)
        return NULL;

    return mcp_engine_get_tools(server_name);
}

cJSON *execute_mcp_tool(
    const char *tool_name,
    const cJSON *arguments
)
{
    if (tool_name == NULL)
        return NULL;

    return mcp_engine_call_tool(
        tool_name,
        arguments
    );
}