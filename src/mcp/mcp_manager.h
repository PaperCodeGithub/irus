#ifndef IRUS_MCP_MANAGER_H
#define IRUS_MCP_MANAGER_H

#include <stdbool.h>
#include <stddef.h>
#include <sys/types.h>
#include <cjson/cJSON.h>
#include "result/tool_result.h"

typedef struct MCP {
    char *id;
    char *name;
    char *description;

    cJSON *capabilities;
    cJSON *tools;

    char *transport;
    char *command;
    cJSON *args;
    cJSON *env;

    pid_t pid;
    int stdin_fd;
    int stdout_fd;
    int next_id;

    char *read_buffer;
    size_t read_length;

    bool enabled;
    bool is_running;
    bool tools_initialized;
} mcp;

typedef struct MCPEngine {
    const char *config_file_path;
    mcp *servers;
} MCPEngine;

cJSON *mcp_engine_get_server_info(void);
cJSON *mcp_engine_get_tools(const char *server_name);
tool_result mcp_engine_call_tool(const char *tool_name, const cJSON *arguments);

int mcp_engine_initialize(MCPEngine *engine, const char *config_file_path);
void mcp_engine_cleanup(MCPEngine *engine);

mcp *mcp_manager_get_servers(const char *config_file_path);
int mcp_manager_start_server(const char *id);
int mcp_manager_stop_server(const char *id);
cJSON *mcp_manager_get_status(const char *id);
cJSON *mcp_manager_get_tools(const char *id);
tool_result mcp_manager_execute_tool(const char *id, const char *tool_name, const cJSON *arguments);
void mcp_manager_free_servers(mcp *servers);

#endif