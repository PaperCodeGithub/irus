#ifndef MCP_H
#define MCP_H

#include <cjson/cJSON.h>
#include "mcp/mcp_manager.h"

int mcp_tools_initialize(MCPEngine *engine);

cJSON *discover_mcp(void);

cJSON *get_mcp_tools(const char *server_name);

void mcp_tools_cleanup(void);
cJSON *execute_mcp_tool(
    const char *tool_name,
    const cJSON *arguments
);
#endif