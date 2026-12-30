#include "mcp.h"


cJSON *discover_mcp(void)
{
    return mcp_engine_get_server_info();
}

cJSON *get_mcp_tools(const char *server_name)
{
    return mcp_engine_get_tools(server_name);
}

tool_result execute_mcp_tool(const char *tool_name, const cJSON *arguments)
{
    return mcp_engine_call_tool(tool_name, arguments);
}
