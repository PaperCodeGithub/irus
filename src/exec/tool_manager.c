#include "tool_manager.h"
#include "tools/mcp.h"
#include "tools/memory_loader.h"
#include "tools/system.h"
#include "mcp/result/tool_result.h"
#include <stdlib.h>
#include <string.h>

static tool_result wrap_json(cJSON *value, tool_status failure, const char *message)
{
    if (value == NULL)
        return tool_result_failure(failure, "%s", message);

    char *json = cJSON_PrintUnformatted(value);

    cJSON_Delete(value);

    if (json == NULL)
        return tool_result_failure(TOOL_INTERNAL_ERROR, "Out of memory");

    tool_result result = tool_result_success(json);

    cJSON_free(json);

    return result;
}

static tool_result run_current_time(const cJSON *arguments)
{
    (void)arguments;

    char buffer[32];

    if (get_current_time(buffer, sizeof(buffer)) != 0)
        return tool_result_failure(TOOL_FAILED, "Could not read the current time");

    return tool_result_success(buffer);
}

static tool_result run_shell_command(const cJSON *arguments)
{
    char *output = NULL;
    int status = execute_shell_command(arguments, &output);
    tool_result result;

    if (status == 0)
        result = tool_result_success(output);
    else
        result = tool_result_failure(TOOL_FAILED, "%s", output != NULL ? output : "The command failed");

    free(output);

    return result;
}

static tool_result run_discover_mcp(const cJSON *arguments)
{
    (void)arguments;

    return wrap_json(discover_mcp(), TOOL_INTERNAL_ERROR, "MCP servers are not loaded");
}

static tool_result run_get_mcp_tools(const cJSON *arguments)
{
    const cJSON *server = cJSON_GetObjectItemCaseSensitive(arguments, "server");

    if (!cJSON_IsString(server))
        return tool_result_failure(TOOL_INVALID_ARGUMENTS, "Argument 'server' must be a string");

    return wrap_json(get_mcp_tools(server->valuestring), TOOL_SERVER_UNAVAILABLE,
                     "Could not get tools; check the server name with discover_mcp");
}

static tool_result run_execute_mcp_tool(const cJSON *arguments)
{
    const cJSON *tool_name = cJSON_GetObjectItemCaseSensitive(arguments, "tool_name");

    if (!cJSON_IsString(tool_name))
        return tool_result_failure(TOOL_INVALID_ARGUMENTS, "Argument 'tool_name' must be a string");

    return execute_mcp_tool(
        tool_name->valuestring,
        cJSON_GetObjectItemCaseSensitive(arguments, "arguments"));
}

static tool_result run_load_skill(const cJSON *arguments)
{
    const cJSON *skill_name =
        cJSON_GetObjectItemCaseSensitive(arguments, "skill_name");

    if (!cJSON_IsString(skill_name))
        return tool_result_failure(
            TOOL_INVALID_ARGUMENTS,
            "Argument 'skill_name' must be a string"
        );

    return memory_load_skill(skill_name->valuestring);
}

typedef tool_result (*tool_handler)(const cJSON *arguments);

static const struct
{
    const char *name;
    tool_handler handler;
    
} native_tools[] = {
    { "get_current_time", run_current_time },
    { "execute_shell_command", run_shell_command },
    { "discover_mcp", run_discover_mcp },
    { "get_mcp_tools", run_get_mcp_tools },
    { "execute_mcp_tool", run_execute_mcp_tool },
    { "load_skill", run_load_skill },
};

static tool_result dispatch_tool(const char *name, const cJSON *arguments)
{
    for (size_t i = 0; i < sizeof(native_tools) / sizeof(native_tools[0]); i++)
    {
        if (strcmp(name, native_tools[i].name) == 0)
            return native_tools[i].handler(arguments);
    }

    return execute_mcp_tool(name, arguments);
}

int execute_tool(const char *name, const cJSON *arguments, char **result)
{
    if (result == NULL)
        return -1;

    *result = NULL;

    if (name == NULL)
        return -1;

    tool_result outcome = dispatch_tool(name, arguments);

    *result = tool_result_to_json(&outcome);

    int status = *result != NULL && outcome.status == TOOL_OK ? 0 : -1;

    tool_result_free(&outcome);

    return status;
}