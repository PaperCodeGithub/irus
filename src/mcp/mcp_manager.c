
#define _POSIX_C_SOURCE 200809L

#include "mcp_manager.h"

#include <errno.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define MCP_TIMEOUT 30000
#define MCP_MAX_MESSAGE (4 * 1024 * 1024)
#define MCP_SHUTDOWN_TIMEOUT 2000
#define MCP_PROTOCOL_VERSION "2024-11-05"

/* ---------------------------------------------------------
 * Active MCP Engine
 * --------------------------------------------------------- */

static MCPEngine *active_engine = NULL;

/* ---------------------------------------------------------
 * Utilities
 * --------------------------------------------------------- */

static char *duplicate_string(const char *value)
{
    if (value == NULL)
        return NULL;

    size_t length = strlen(value) + 1;
    char *copy = malloc(length);

    if (copy != NULL)
        memcpy(copy, value, length);

    return copy;
}


static MCPServerConfig *find_server(
    MCPEngine *engine,
    const char *name
)
{
    if (engine == NULL || name == NULL)
        return NULL;

    for (size_t i = 0; i < engine->server_count; i++)
    {
        if (engine->servers[i].name != NULL &&
            strcmp(engine->servers[i].name, name) == 0)
            return &engine->servers[i];
    }

    return NULL;
}


static void close_fd(int *fd)
{
    if (fd != NULL && *fd >= 0)
    {
        close(*fd);
        *fd = -1;
    }
}


/* ---------------------------------------------------------
 * Configuration Validation
 * --------------------------------------------------------- */

static int validate_string_array(const cJSON *array)
{
    if (!cJSON_IsArray(array))
        return -1;

    const cJSON *item;

    cJSON_ArrayForEach(item, array)
    {
        if (!cJSON_IsString(item) || item->valuestring == NULL)
            return -1;
    }

    return 0;
}


static int validate_environment(const cJSON *env)
{
    if (env == NULL)
        return 0;

    if (!cJSON_IsObject(env))
        return -1;

    const cJSON *item;

    cJSON_ArrayForEach(item, env)
    {
        if (item->string == NULL ||
            !cJSON_IsString(item) ||
            item->valuestring == NULL)
            return -1;
    }

    return 0;
}


static int load_server(
    MCPServerConfig *server,
    const char *name,
    const cJSON *config
)
{
    if (server == NULL || name == NULL ||
        !cJSON_IsObject(config))
        return -1;

    const cJSON *enabled =
        cJSON_GetObjectItemCaseSensitive(config, "enabled");

    const cJSON *transport =
        cJSON_GetObjectItemCaseSensitive(config, "transport");

    const cJSON *command =
        cJSON_GetObjectItemCaseSensitive(config, "command");

    const cJSON *args =
        cJSON_GetObjectItemCaseSensitive(config, "args");

    const cJSON *env =
        cJSON_GetObjectItemCaseSensitive(config, "env");

    if (!cJSON_IsBool(enabled))
        return -1;

    if (!cJSON_IsString(transport) ||
        transport->valuestring == NULL)
        return -1;

    if (strcmp(transport->valuestring, "stdio") != 0)
        return -1;

    if (!cJSON_IsString(command) ||
        command->valuestring == NULL ||
        command->valuestring[0] == '\0')
        return -1;

    if (args != NULL && validate_string_array(args) != 0)
        return -1;

    if (validate_environment(env) != 0)
        return -1;

    server->name = duplicate_string(name);
    server->transport = duplicate_string(transport->valuestring);
    server->command = duplicate_string(command->valuestring);

    if (server->name == NULL ||
        server->transport == NULL ||
        server->command == NULL)
        return -1;

    server->enabled = cJSON_IsTrue(enabled);

    /*
     * These references belong to config_root.
     * They must not be freed separately.
     */
    server->args = args;
    server->env = env;

    server->pid = -1;
    server->stdin_fd = -1;
    server->stdout_fd = -1;
    server->next_id = 1;
    server->running = false;

    return 0;
}


/* ---------------------------------------------------------
 * Configuration Initialization
 * --------------------------------------------------------- */

int mcp_engine_initialize(
    MCPEngine *engine,
    const char *config_path
)
{
    if (engine == NULL || config_path == NULL)
        return -1;

    memset(engine, 0, sizeof(*engine));

    FILE *file = fopen(config_path, "rb");

    if (file == NULL)
    {
        fprintf(stderr, "[MCP] Cannot open configuration: %s\n",
                config_path);
        return -1;
    }

    if (fseek(file, 0, SEEK_END) != 0)
    {
        fclose(file);
        return -1;
    }

    long file_size = ftell(file);

    if (file_size <= 0 ||
        fseek(file, 0, SEEK_SET) != 0)
    {
        fclose(file);
        return -1;
    }

    char *buffer = malloc((size_t)file_size + 1);

    if (buffer == NULL)
    {
        fclose(file);
        return -1;
    }

    size_t bytes_read =
        fread(buffer, 1, (size_t)file_size, file);

    fclose(file);

    if (bytes_read != (size_t)file_size)
    {
        free(buffer);
        return -1;
    }

    buffer[bytes_read] = '\0';

    engine->config_root = cJSON_Parse(buffer);

    free(buffer);

    if (engine->config_root == NULL)
    {
        fprintf(stderr, "[MCP] Invalid JSON configuration.\n");
        return -1;
    }

    const cJSON *servers =
        cJSON_GetObjectItemCaseSensitive(
            engine->config_root,
            "servers"
        );

    if (!cJSON_IsObject(servers))
        goto error;

    size_t count = (size_t)cJSON_GetArraySize(servers);

    if (count > 0)
    {
        engine->servers = calloc(
            count,
            sizeof(MCPServerConfig)
        );

        if (engine->servers == NULL)
            goto error;
    }

    const cJSON *item;
    size_t index = 0;

    cJSON_ArrayForEach(item, servers)
    {
        if (item->string == NULL)
            goto error;

        /*
         * Include the current entry in cleanup even if
         * load_server() fails partway through allocation.
         */
        engine->server_count = index + 1;

        if (load_server(
                &engine->servers[index],
                item->string,
                item
            ) != 0)
            goto error;

        index++;
    }

    /*
     * Register the engine only after successful loading.
     * No MCP processes are launched here.
     */
    active_engine = engine;

    printf("[MCP] Loaded %zu server configurations.\n", count);

    return 0;

error:
    fprintf(stderr, "[MCP] Configuration validation failed.\n");

    mcp_engine_cleanup(engine);

    return -1;
}


/* ---------------------------------------------------------
 * Process Argument Construction
 * --------------------------------------------------------- */

static char **build_argv(const MCPServerConfig *server)
{
    if (server == NULL)
        return NULL;

    size_t arg_count = server->args != NULL
        ? (size_t)cJSON_GetArraySize(server->args)
        : 0;

    char **argv = calloc(arg_count + 2, sizeof(char *));

    if (argv == NULL)
        return NULL;

    argv[0] = server->command;

    for (size_t i = 0; i < arg_count; i++)
    {
        const cJSON *arg =
            cJSON_GetArrayItem(server->args, (int)i);

        if (!cJSON_IsString(arg) || arg->valuestring == NULL)
        {
            free(argv);
            return NULL;
        }

        argv[i + 1] = arg->valuestring;
    }

    argv[arg_count + 1] = NULL;

    return argv;
}


/* ---------------------------------------------------------
 * Process Shutdown
 * --------------------------------------------------------- */

int mcp_engine_stop_server(
    MCPEngine *engine,
    const char *mcp
)
{
    MCPServerConfig *server = find_server(engine, mcp);

    if (server == NULL)
        return -1;

    if (!server->running)
        return 0;

    close_fd(&server->stdin_fd);
    close_fd(&server->stdout_fd);

    if (server->pid > 0)
    {
        pid_t pid = server->pid;

        if (kill(pid, SIGTERM) != 0 && errno != ESRCH)
            return -1;

        int status;
        pid_t result = -1;

        struct timespec delay = {
            .tv_sec = 0,
            .tv_nsec = 100000000
        };

        int attempts = MCP_SHUTDOWN_TIMEOUT / 100;

        for (int i = 0; i < attempts; i++)
        {
            result = waitpid(pid, &status, WNOHANG);

            if (result == pid ||
                (result < 0 && errno == ECHILD))
                break;

            if (result < 0 && errno != EINTR)
                break;

            nanosleep(&delay, NULL);
        }

        if (result == 0)
        {
            kill(pid, SIGKILL);

            do
            {
                result = waitpid(pid, &status, 0);
            }
            while (result < 0 && errno == EINTR);
        }

        if (result < 0 && errno != ECHILD)
            return -1;
    }

    server->pid = -1;
    server->running = false;

    return 0;
}


/* ---------------------------------------------------------
 * JSON-RPC Communication
 * --------------------------------------------------------- */

static int write_all(
    int fd,
    const char *data,
    size_t length
)
{
    size_t sent = 0;

    while (sent < length)
    {
        ssize_t n = write(
            fd,
            data + sent,
            length - sent
        );

        if (n < 0 && errno == EINTR)
            continue;

        if (n <= 0)
            return -1;

        sent += (size_t)n;
    }

    return 0;
}


static int send_message(
    MCPServerConfig *server,
    cJSON *message
)
{
    if (server == NULL || message == NULL)
    {
        cJSON_Delete(message);
        return -1;
    }

    char *json = cJSON_PrintUnformatted(message);

    cJSON_Delete(message);

    if (json == NULL)
        return -1;

    size_t length = strlen(json);

    int result = write_all(
        server->stdin_fd,
        json,
        length
    );

    if (result == 0)
        result = write_all(server->stdin_fd, "\n", 1);

    free(json);

    return result;
}


static char *read_line(MCPServerConfig *server)
{
    if (server == NULL || server->stdout_fd < 0)
        return NULL;

    size_t capacity = 1024;
    size_t used = 0;

    char *buffer = malloc(capacity);

    if (buffer == NULL)
        return NULL;

    while (used < MCP_MAX_MESSAGE)
    {
        struct pollfd pfd = {
            .fd = server->stdout_fd,
            .events = POLLIN
        };

        int result;

        do
        {
            result = poll(&pfd, 1, MCP_TIMEOUT);
        }
        while (result < 0 && errno == EINTR);

        if (result <= 0)
            break;

        if (pfd.revents & (POLLERR | POLLNVAL))
            break;

        if (!(pfd.revents & (POLLIN | POLLHUP)))
            break;

        char ch;

        ssize_t n = read(server->stdout_fd, &ch, 1);

        if (n < 0 && errno == EINTR)
            continue;

        if (n <= 0)
            break;

        if (ch == '\n')
        {
            buffer[used] = '\0';
            return buffer;
        }

        if (used + 1 >= capacity)
        {
            size_t new_capacity = capacity * 2;

            if (new_capacity > MCP_MAX_MESSAGE)
                new_capacity = MCP_MAX_MESSAGE;

            char *new_buffer = realloc(buffer, new_capacity);

            if (new_buffer == NULL)
                break;

            buffer = new_buffer;
            capacity = new_capacity;
        }

        buffer[used++] = ch;
    }

    free(buffer);

    return NULL;
}


/* ---------------------------------------------------------
 * JSON-RPC Requests
 * --------------------------------------------------------- */

static cJSON *mcp_request(
    MCPServerConfig *server,
    const char *method,
    const cJSON *params
)
{
    if (server == NULL ||
        !server->running ||
        method == NULL)
        return NULL;

    int id = server->next_id++;

    cJSON *request = cJSON_CreateObject();

    if (request == NULL)
        return NULL;

    if (cJSON_AddStringToObject(
            request, "jsonrpc", "2.0") == NULL ||
        cJSON_AddNumberToObject(
            request, "id", id) == NULL ||
        cJSON_AddStringToObject(
            request, "method", method) == NULL)
    {
        cJSON_Delete(request);
        return NULL;
    }

    if (params != NULL)
    {
        cJSON *params_copy = cJSON_Duplicate(params, 1);

        if (params_copy == NULL)
        {
            cJSON_Delete(request);
            return NULL;
        }

        if (!cJSON_AddItemToObject(
                request, "params", params_copy))
        {
            cJSON_Delete(params_copy);
            cJSON_Delete(request);
            return NULL;
        }
    }

    if (send_message(server, request) != 0)
        return NULL;

    while (1)
    {
        char *line = read_line(server);

        if (line == NULL)
            return NULL;

        cJSON *response = cJSON_Parse(line);

        free(line);

        if (response == NULL)
            continue;

        const cJSON *response_id =
            cJSON_GetObjectItemCaseSensitive(response, "id");

        if (!cJSON_IsNumber(response_id) ||
            response_id->valueint != id)
        {
            cJSON_Delete(response);
            continue;
        }

        const cJSON *error =
            cJSON_GetObjectItemCaseSensitive(response, "error");

        if (error != NULL)
        {
            cJSON_Delete(response);
            return NULL;
        }

        const cJSON *result =
            cJSON_GetObjectItemCaseSensitive(response, "result");

        if (result == NULL)
        {
            cJSON_Delete(response);
            return NULL;
        }

        cJSON *result_copy = cJSON_Duplicate(result, 1);

        cJSON_Delete(response);

        return result_copy;
    }
}


static int send_notification(
    MCPServerConfig *server,
    const char *method
)
{
    if (server == NULL || method == NULL)
        return -1;

    cJSON *notification = cJSON_CreateObject();

    if (notification == NULL)
        return -1;

    if (cJSON_AddStringToObject(
            notification, "jsonrpc", "2.0") == NULL ||
        cJSON_AddStringToObject(
            notification, "method", method) == NULL)
    {
        cJSON_Delete(notification);
        return -1;
    }

    return send_message(server, notification);
}


/* ---------------------------------------------------------
 * MCP Initialization
 * --------------------------------------------------------- */

int mcp_engine_run_server(
    MCPEngine *engine,
    const char *mcp
)
{
    MCPServerConfig *server = find_server(engine, mcp);

    if (server == NULL || !server->enabled)
        return -1;

    if (server->running)
        return 0;

    int to_child[2] = {-1, -1};
    int from_child[2] = {-1, -1};

    if (pipe(to_child) != 0)
        return -1;

    if (pipe(from_child) != 0)
    {
        close(to_child[0]);
        close(to_child[1]);
        return -1;
    }

    char **argv = build_argv(server);

    if (argv == NULL)
    {
        close(to_child[0]);
        close(to_child[1]);
        close(from_child[0]);
        close(from_child[1]);
        return -1;
    }

    pid_t pid = fork();

    if (pid < 0)
    {
        free(argv);
        close(to_child[0]);
        close(to_child[1]);
        close(from_child[0]);
        close(from_child[1]);
        return -1;
    }

    if (pid == 0)
    {
        if (dup2(to_child[0], STDIN_FILENO) < 0 ||
            dup2(from_child[1], STDOUT_FILENO) < 0)
            _exit(127);

        close(to_child[0]);
        close(to_child[1]);
        close(from_child[0]);
        close(from_child[1]);

        if (server->env != NULL)
        {
            const cJSON *item;

            cJSON_ArrayForEach(item, server->env)
            {
                if (setenv(
                        item->string,
                        item->valuestring,
                        1
                    ) != 0)
                    _exit(127);
            }
        }

        execvp(server->command, argv);

        _exit(127);
    }

    free(argv);

    close(to_child[0]);
    close(from_child[1]);

    server->pid = pid;
    server->stdin_fd = to_child[1];
    server->stdout_fd = from_child[0];
    server->running = true;
    server->next_id = 1;

    /* Build initialize parameters. */

    cJSON *params = cJSON_CreateObject();
    cJSON *capabilities = cJSON_CreateObject();
    cJSON *client_info = cJSON_CreateObject();

    if (params == NULL ||
        capabilities == NULL ||
        client_info == NULL)
    {
        cJSON_Delete(params);
        cJSON_Delete(capabilities);
        cJSON_Delete(client_info);

        mcp_engine_stop_server(engine, mcp);
        return -1;
    }

    if (cJSON_AddStringToObject(
            params,
            "protocolVersion",
            MCP_PROTOCOL_VERSION
        ) == NULL ||
        !cJSON_AddItemToObject(
            params,
            "capabilities",
            capabilities
        ))
    {
        cJSON_Delete(capabilities);
        cJSON_Delete(client_info);
        cJSON_Delete(params);

        mcp_engine_stop_server(engine, mcp);
        return -1;
    }

    if (cJSON_AddStringToObject(
            client_info, "name", "IRUS") == NULL ||
        cJSON_AddStringToObject(
            client_info, "version", "0.1.0") == NULL ||
        !cJSON_AddItemToObject(
            params, "clientInfo", client_info))
    {
        cJSON_Delete(client_info);
        cJSON_Delete(params);

        mcp_engine_stop_server(engine, mcp);
        return -1;
    }

    cJSON *result = mcp_request(
        server,
        "initialize",
        params
    );

    cJSON_Delete(params);

    if (result == NULL)
    {
        fprintf(stderr, "[MCP] Initialization failed: %s\n", mcp);
        mcp_engine_stop_server(engine, mcp);
        return -1;
    }

    cJSON_Delete(result);

    if (send_notification(
            server,
            "notifications/initialized"
        ) != 0)
    {
        mcp_engine_stop_server(engine, mcp);
        return -1;
    }

    printf("[MCP] Server started: %s\n", mcp);

    return 0;
}


/* ---------------------------------------------------------
 * Get MCP Tools
 *
 * Standalone interface.
 * Starts the selected server only when needed.
 * --------------------------------------------------------- */

cJSON *mcp_engine_get_tools(const char *mcp)
{
    MCPServerConfig *server = find_server(active_engine, mcp);

    if (server == NULL || !server->enabled)
        return NULL;

    if (!server->running)
    {
        if (mcp_engine_run_server(active_engine, mcp) != 0)
            return NULL;

        server = find_server(active_engine, mcp);

        if (server == NULL)
            return NULL;
    }

    cJSON *result = mcp_request(
        server,
        "tools/list",
        NULL
    );

    if (result == NULL)
        return NULL;

    const cJSON *tools =
        cJSON_GetObjectItemCaseSensitive(result, "tools");

    if (!cJSON_IsArray(tools))
    {
        cJSON_Delete(result);
        return NULL;
    }

    cJSON *tools_copy = cJSON_Duplicate(tools, 1);

    cJSON_Delete(result);

    return tools_copy;
}


/* ---------------------------------------------------------
 * Get All MCP Servers
 *
 * Standalone interface.
 * Does not launch any server.
 * --------------------------------------------------------- */

cJSON *mcp_engine_get_server_info(void)
{
    const MCPEngine *engine = active_engine;

    if (engine == NULL)
        return NULL;

    cJSON *root = cJSON_CreateObject();
    cJSON *servers = cJSON_CreateObject();

    if (root == NULL || servers == NULL)
    {
        cJSON_Delete(root);
        cJSON_Delete(servers);
        return NULL;
    }

    if (!cJSON_AddItemToObject(root, "servers", servers))
    {
        cJSON_Delete(servers);
        cJSON_Delete(root);
        return NULL;
    }

    const cJSON *config_servers =
        cJSON_GetObjectItemCaseSensitive(
            engine->config_root,
            "servers"
        );

    if (!cJSON_IsObject(config_servers))
    {
        cJSON_Delete(root);
        return NULL;
    }

    for (size_t i = 0; i < engine->server_count; i++)
    {
        const MCPServerConfig *server = &engine->servers[i];

        if (!server->enabled)
            continue;

        const cJSON *server_config =
            cJSON_GetObjectItemCaseSensitive(
                config_servers,
                server->name
            );

        if (!cJSON_IsObject(server_config))
            continue;

        const cJSON *description =
            cJSON_GetObjectItemCaseSensitive(
                server_config,
                "description"
            );

        const cJSON *capabilities =
            cJSON_GetObjectItemCaseSensitive(
                server_config,
                "capabilities"
            );

        cJSON *entry = cJSON_CreateObject();
        cJSON *capabilities_copy = NULL;

        if (entry == NULL)
        {
            cJSON_Delete(root);
            return NULL;
        }

        if (cJSON_IsString(description))
        {
            if (cJSON_AddStringToObject(
                    entry,
                    "description",
                    description->valuestring
                ) == NULL)
            {
                cJSON_Delete(entry);
                cJSON_Delete(root);
                return NULL;
            }
        }
        else
        {
            if (cJSON_AddStringToObject(
                    entry,
                    "description",
                    ""
                ) == NULL)
            {
                cJSON_Delete(entry);
                cJSON_Delete(root);
                return NULL;
            }
        }

        if (cJSON_IsArray(capabilities))
            capabilities_copy = cJSON_Duplicate(capabilities, 1);
        else
            capabilities_copy = cJSON_CreateArray();

        if (capabilities_copy == NULL)
        {
            cJSON_Delete(entry);
            cJSON_Delete(root);
            return NULL;
        }

        if (!cJSON_AddItemToObject(
                entry,
                "capabilities",
                capabilities_copy
            ))
        {
            cJSON_Delete(capabilities_copy);
            cJSON_Delete(entry);
            cJSON_Delete(root);
            return NULL;
        }

        if (!cJSON_AddItemToObject(
                servers,
                server->name,
                entry
            ))
        {
            cJSON_Delete(entry);
            cJSON_Delete(root);
            return NULL;
        }
    }

    return root;
}



cJSON *mcp_engine_call_tool(
    const char *tool_name,
    const cJSON *arguments
)
{
    if (active_engine == NULL || tool_name == NULL)
        return NULL;

    for (size_t i = 0; i < active_engine->server_count; i++)
    {
        MCPServerConfig *server = &active_engine->servers[i];

        if (!server->enabled)
            continue;

        /* Start the server if it is not running */
        if (!server->running)
        {
            if (mcp_engine_run_server(
                    active_engine,
                    server->name
                ) != 0)
            {
                continue;
            }
        }

        /* Retrieve the server's available tools */
        cJSON *tools_response = mcp_request(
            server,
            "tools/list",
            NULL
        );

        if (tools_response == NULL)
            continue;

        const cJSON *tools = cJSON_GetObjectItemCaseSensitive(
            tools_response,
            "tools"
        );

        if (!cJSON_IsArray(tools))
        {
            cJSON_Delete(tools_response);
            continue;
        }

        /* Find the server that owns the requested tool */
        const cJSON *tool = NULL;
        int found = 0;

        cJSON_ArrayForEach(tool, tools)
        {
            const cJSON *name = cJSON_GetObjectItemCaseSensitive(
                tool,
                "name"
            );

            if (cJSON_IsString(name) &&
                name->valuestring != NULL &&
                strcmp(name->valuestring, tool_name) == 0)
            {
                found = 1;
                break;
            }
        }

        cJSON_Delete(tools_response);

        if (!found)
            continue;

        /* Construct tools/call parameters */
        cJSON *params = cJSON_CreateObject();

        if (params == NULL)
            return NULL;

        if (cJSON_AddStringToObject(
                params,
                "name",
                tool_name
            ) == NULL)
        {
            cJSON_Delete(params);
            return NULL;
        }

        cJSON *tool_arguments = arguments != NULL
            ? cJSON_Duplicate(arguments, 1)
            : cJSON_CreateObject();

        if (tool_arguments == NULL)
        {
            cJSON_Delete(params);
            return NULL;
        }

        if (!cJSON_IsObject(tool_arguments) ||
            !cJSON_AddItemToObject(
                params,
                "arguments",
                tool_arguments
            ))
        {
            cJSON_Delete(tool_arguments);
            cJSON_Delete(params);
            return NULL;
        }

        /* Execute the MCP tool */
        cJSON *response = mcp_request(
            server,
            "tools/call",
            params
        );

        cJSON_Delete(params);

        return response;
    }

    return NULL;
}


/* ---------------------------------------------------------
 * Cleanup
 * --------------------------------------------------------- */

void mcp_engine_cleanup(MCPEngine *engine)
{
    if (engine == NULL)
        return;

    if (active_engine == engine)
        active_engine = NULL;

    for (size_t i = 0; i < engine->server_count; i++)
    {
        MCPServerConfig *server = &engine->servers[i];

        if (server->running)
            mcp_engine_stop_server(engine, server->name);

        free(server->name);
        free(server->transport);
        free(server->command);
    }

    free(engine->servers);

    cJSON_Delete(engine->config_root);

    memset(engine, 0, sizeof(*engine));
}
