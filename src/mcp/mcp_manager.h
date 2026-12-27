
#ifndef IRUS_MCP_ENGINE_H
#define IRUS_MCP_ENGINE_H

#include <stdbool.h>
#include <stddef.h>
#include <sys/types.h>
#include <cjson/cJSON.h>

typedef struct {
    char *name;
    char *transport;
    char *command;

    bool enabled;

    const cJSON *args;
    const cJSON *env;

    pid_t pid;
    int stdin_fd;
    int stdout_fd;
    int next_id;
    bool running;

} MCPServerConfig;

typedef struct {
    cJSON *config_root;
    MCPServerConfig *servers;
    size_t server_count;
} MCPEngine;

int mcp_engine_initialize(MCPEngine *engine, const char *config_path);

int mcp_engine_run_server(MCPEngine *engine, const char *mcp);

int mcp_engine_stop_server(MCPEngine *engine, const char *mcp);

cJSON *mcp_engine_get_tools(const char *mcp);

cJSON *mcp_engine_get_server_info(void);

void mcp_engine_cleanup(MCPEngine *engine);

cJSON *mcp_engine_call_tool(
    const char *tool_name,
    const cJSON *arguments
);

#endif
