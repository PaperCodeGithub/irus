#define _POSIX_C_SOURCE 200809L

#include "mcp_manager.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define RESPONSE_TIMEOUT_MS 10000
#define SHUTDOWN_GRACE_MS 500
#define MAX_MESSAGE_SIZE (4 * 1024 * 1024)
#define MAX_TOOL_PAGES 100
#define PROTOCOL_VERSION "2025-11-25"

static mcp *active_servers = NULL;
static bool request_timed_out = false;

static const char *get_string(const cJSON *object, const char *key)
{
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(object, key);

    return cJSON_IsString(item) ? item->valuestring : NULL;
}

static long long now_ms(void)
{
    struct timespec now;

    clock_gettime(CLOCK_MONOTONIC, &now);

    return (long long)now.tv_sec * 1000 + now.tv_nsec / 1000000;
}

static void sleep_ms(long milliseconds)
{
    struct timespec delay = {
        .tv_sec = milliseconds / 1000,
        .tv_nsec = (milliseconds % 1000) * 1000000
    };

    nanosleep(&delay, NULL);
}

static mcp *find_server(const char *id)
{
    if (id == NULL || active_servers == NULL)
        return NULL;

    for (mcp *server = active_servers; server->name != NULL; server++)
    {
        if (strcmp(server->id, id) == 0)
            return server;
    }

    return NULL;
}

static void reset_connection(mcp *server)
{
    if (server->stdin_fd >= 0)
        close(server->stdin_fd);

    if (server->stdout_fd >= 0)
        close(server->stdout_fd);

    free(server->read_buffer);
    cJSON_Delete(server->tools);

    server->read_buffer = NULL;
    server->read_length = 0;
    server->tools = NULL;
    server->tools_initialized = false;
    server->stdin_fd = -1;
    server->stdout_fd = -1;
    server->pid = -1;
    server->next_id = 1;
    server->is_running = false;
}

static bool wait_for_exit(pid_t pid, int timeout_ms)
{
    long long deadline = now_ms() + timeout_ms;

    while (true)
    {
        pid_t result = waitpid(pid, NULL, WNOHANG);

        if (result == pid || (result == -1 && errno != EINTR))
            return true;

        if (now_ms() >= deadline)
            return false;

        sleep_ms(10);
    }
}

static void shutdown_server(mcp *server)
{
    if (server->pid > 0)
    {
        if (server->stdin_fd >= 0)
        {
            close(server->stdin_fd);
            server->stdin_fd = -1;
        }

        if (!wait_for_exit(server->pid, SHUTDOWN_GRACE_MS))
        {
            kill(server->pid, SIGTERM);

            if (!wait_for_exit(server->pid, SHUTDOWN_GRACE_MS))
            {
                kill(server->pid, SIGKILL);

                while (waitpid(server->pid, NULL, 0) == -1 && errno == EINTR)
                {
                }
            }
        }
    }

    reset_connection(server);
}

static void refresh_process_state(mcp *server)
{
    if (!server->is_running)
        return;

    pid_t result = waitpid(server->pid, NULL, WNOHANG);

    if (result == server->pid || (result == -1 && errno == ECHILD))
        reset_connection(server);
}

static bool wait_for_fd(int fd, short events, long long deadline)
{
    while (true)
    {
        long long remaining = deadline - now_ms();

        if (remaining <= 0)
            return false;

        struct pollfd descriptor = { .fd = fd, .events = events };

        int ready = poll(&descriptor, 1, (int)remaining);

        if (ready > 0)
            return (descriptor.revents & (POLLERR | POLLNVAL)) == 0;

        if (ready == 0 || errno != EINTR)
            return false;
    }
}

static bool write_all(int fd, const char *data, size_t length, long long deadline)
{
    size_t offset = 0;

    while (offset < length)
    {
        if (!wait_for_fd(fd, POLLOUT, deadline))
            return false;

        ssize_t written = write(fd, data + offset, length - offset);

        if (written > 0)
            offset += (size_t)written;
        else if (written == 0 || (errno != EINTR && errno != EAGAIN))
            return false;
    }

    return true;
}

static bool write_message(mcp *server, const cJSON *message, long long deadline)
{
    char *json = cJSON_PrintUnformatted(message);

    if (json == NULL)
        return false;

    bool sent = write_all(server->stdin_fd, json, strlen(json), deadline) &&
                write_all(server->stdin_fd, "\n", 1, deadline);

    cJSON_free(json);

    return sent;
}

static char *take_line(mcp *server)
{
    if (server->read_length == 0)
        return NULL;

    char *newline = memchr(server->read_buffer, '\n', server->read_length);

    if (newline == NULL)
        return NULL;

    size_t line_length = (size_t)(newline - server->read_buffer);
    char *line = malloc(line_length + 1);

    if (line == NULL)
        return NULL;

    memcpy(line, server->read_buffer, line_length);
    line[line_length] = '\0';

    server->read_length -= line_length + 1;
    memmove(server->read_buffer, newline + 1, server->read_length);

    return line;
}

static bool fill_read_buffer(mcp *server, long long deadline)
{
    char chunk[4096];

    if (!wait_for_fd(server->stdout_fd, POLLIN, deadline))
        return false;

    ssize_t received = read(server->stdout_fd, chunk, sizeof(chunk));

    if (received < 0)
        return errno == EINTR || errno == EAGAIN;

    if (received == 0 || server->read_length + (size_t)received > MAX_MESSAGE_SIZE)
        return false;

    char *grown = realloc(server->read_buffer, server->read_length + (size_t)received);

    if (grown == NULL)
        return false;

    memcpy(grown + server->read_length, chunk, (size_t)received);

    server->read_buffer = grown;
    server->read_length += (size_t)received;

    return true;
}

static cJSON *read_message(mcp *server, long long deadline)
{
    while (now_ms() < deadline)
    {
        char *line = take_line(server);

        if (line == NULL)
        {
            if (!fill_read_buffer(server, deadline))
                return NULL;

            continue;
        }

        cJSON *message = cJSON_Parse(line);

        free(line);

        if (message != NULL)
            return message;
    }

    return NULL;
}

static cJSON *create_message(const char *method, cJSON *params)
{
    cJSON *message = cJSON_CreateObject();

    if (message == NULL ||
        !cJSON_AddStringToObject(message, "jsonrpc", "2.0") ||
        !cJSON_AddStringToObject(message, "method", method))
    {
        cJSON_Delete(message);
        cJSON_Delete(params);
        return NULL;
    }

    if (params != NULL)
        cJSON_AddItemToObject(message, "params", params);

    return message;
}

static bool answer_server_request(mcp *server, const cJSON *request, long long deadline)
{
    cJSON *reply = cJSON_CreateObject();

    if (reply == NULL)
        return false;

    const cJSON *id = cJSON_GetObjectItemCaseSensitive(request, "id");

    cJSON_AddStringToObject(reply, "jsonrpc", "2.0");
    cJSON_AddItemToObject(reply, "id", cJSON_Duplicate(id, 1));

    if (strcmp(get_string(request, "method"), "ping") == 0)
    {
        cJSON_AddObjectToObject(reply, "result");
    }
    else
    {
        cJSON *error = cJSON_AddObjectToObject(reply, "error");

        cJSON_AddNumberToObject(error, "code", -32601);
        cJSON_AddStringToObject(error, "message", "Method not found");
    }

    bool sent = write_message(server, reply, deadline);

    cJSON_Delete(reply);

    return sent;
}

static cJSON *send_request(mcp *server, const char *method, cJSON *params)
{
    request_timed_out = false;

    int request_id = server->next_id++;
    long long deadline = now_ms() + RESPONSE_TIMEOUT_MS;
    cJSON *request = create_message(method, params);

    if (request == NULL)
        return NULL;

    bool sent = cJSON_AddNumberToObject(request, "id", request_id) &&
                write_message(server, request, deadline);

    cJSON_Delete(request);

    while (sent)
    {
        cJSON *message = read_message(server, deadline);

        if (message == NULL)
            break;

        const cJSON *id = cJSON_GetObjectItemCaseSensitive(message, "id");

        if (get_string(message, "method") != NULL)
        {
            if (id != NULL)
                sent = answer_server_request(server, message, deadline);
        }
        else if (cJSON_IsNumber(id) && id->valuedouble == request_id)
        {
            return message;
        }

        cJSON_Delete(message);
    }

    request_timed_out = now_ms() >= deadline;
    shutdown_server(server);

    return NULL;
}

static cJSON *request_result(mcp *server, const char *method, cJSON *params)
{
    cJSON *response = send_request(server, method, params);

    if (response == NULL)
        return NULL;

    cJSON *result = NULL;

    if (cJSON_GetObjectItemCaseSensitive(response, "error") == NULL)
        result = cJSON_DetachItemFromObjectCaseSensitive(response, "result");

    cJSON_Delete(response);

    if (!cJSON_IsObject(result))
    {
        cJSON_Delete(result);
        return NULL;
    }

    return result;
}

static bool initialize_connection(mcp *server)
{
    cJSON *params = cJSON_CreateObject();

    if (params == NULL)
        return false;

    cJSON_AddStringToObject(params, "protocolVersion", PROTOCOL_VERSION);
    cJSON_AddObjectToObject(params, "capabilities");

    cJSON *client_info = cJSON_AddObjectToObject(params, "clientInfo");

    cJSON_AddStringToObject(client_info, "name", "IRUS");
    cJSON_AddStringToObject(client_info, "version", "0.1.0");

    cJSON *result = request_result(server, "initialize", params);

    if (result == NULL)
        return false;

    cJSON_Delete(result);

    cJSON *notification = create_message("notifications/initialized", NULL);

    if (notification == NULL)
        return false;

    bool sent = write_message(server, notification, now_ms() + RESPONSE_TIMEOUT_MS);

    cJSON_Delete(notification);

    return sent;
}

static cJSON *fetch_all_tools(mcp *server)
{
    cJSON *all_tools = cJSON_CreateArray();
    char *cursor = NULL;

    for (int page = 0; all_tools != NULL && page < MAX_TOOL_PAGES; page++)
    {
        cJSON *params = cJSON_CreateObject();

        if (params == NULL)
            break;

        if (cursor != NULL)
            cJSON_AddStringToObject(params, "cursor", cursor);

        free(cursor);
        cursor = NULL;

        cJSON *result = request_result(server, "tools/list", params);
        cJSON *tools = cJSON_GetObjectItemCaseSensitive(result, "tools");

        if (!cJSON_IsArray(tools))
        {
            cJSON_Delete(result);
            break;
        }

        while (tools->child != NULL)
            cJSON_AddItemToArray(all_tools, cJSON_DetachItemViaPointer(tools, tools->child));

        const char *next_cursor = get_string(result, "nextCursor");

        if (next_cursor == NULL)
        {
            cJSON_Delete(result);
            return all_tools;
        }

        cursor = strdup(next_cursor);
        cJSON_Delete(result);

        if (cursor == NULL)
            break;
    }

    free(cursor);
    cJSON_Delete(all_tools);

    return NULL;
}

static bool is_string_collection(const cJSON *collection)
{
    const cJSON *item = NULL;

    cJSON_ArrayForEach(item, collection)
    {
        if (!cJSON_IsString(item))
            return false;
    }

    return true;
}

static cJSON *copy_or_create(const cJSON *source, bool is_array)
{
    if (source != NULL)
        return cJSON_Duplicate(source, 1);

    return is_array ? cJSON_CreateArray() : cJSON_CreateObject();
}

static bool parse_server(mcp *server, const cJSON *entry)
{
    server->pid = -1;
    server->stdin_fd = -1;
    server->stdout_fd = -1;
    server->next_id = 1;
    server->name = strdup(entry->string);

    size_t name_length = server->name != NULL ? strlen(server->name) : 0;

    if (name_length == 0 || strstr(server->name, "__") != NULL || server->name[name_length - 1] == '_')
        return false;

    const char *id = get_string(entry, "id");
    const char *description = get_string(entry, "description");
    const char *transport = get_string(entry, "transport");
    const char *command = get_string(entry, "command");

    const cJSON *args = cJSON_GetObjectItemCaseSensitive(entry, "args");
    const cJSON *env = cJSON_GetObjectItemCaseSensitive(entry, "env");
    const cJSON *capabilities = cJSON_GetObjectItemCaseSensitive(entry, "capabilities");

    if (id == NULL || id[0] == '\0' || description == NULL || transport == NULL ||
        (args != NULL && (!cJSON_IsArray(args) || !is_string_collection(args))) ||
        (env != NULL && (!cJSON_IsObject(env) || !is_string_collection(env))) ||
        (capabilities != NULL && !cJSON_IsArray(capabilities)) ||
        (strcmp(transport, "stdio") == 0 && (command == NULL || command[0] == '\0')))
    {
        return false;
    }

    server->id = strdup(id);
    server->description = strdup(description);
    server->transport = strdup(transport);
    server->command = strdup(command != NULL ? command : "");
    server->args = copy_or_create(args, true);
    server->env = copy_or_create(env, false);
    server->capabilities = copy_or_create(capabilities, true);
    server->enabled = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(entry, "enabled"));

    return server->id && server->description && server->transport && server->command &&
           server->args && server->env && server->capabilities;
}

static cJSON *load_json_file(const char *path)
{
    FILE *file = fopen(path, "rb");

    if (file == NULL)
        return NULL;

    char *buffer = malloc(MAX_MESSAGE_SIZE + 1);
    cJSON *root = NULL;

    if (buffer != NULL)
    {
        size_t length = fread(buffer, 1, MAX_MESSAGE_SIZE, file);

        if (!ferror(file) && feof(file))
        {
            buffer[length] = '\0';
            root = cJSON_Parse(buffer);
        }
    }

    free(buffer);
    fclose(file);

    return root;
}

static mcp *build_registry(const cJSON *entries)
{
    mcp *servers = calloc((size_t)cJSON_GetArraySize(entries) + 1, sizeof(mcp));

    if (servers == NULL)
        return NULL;

    size_t count = 0;
    const cJSON *entry = NULL;

    cJSON_ArrayForEach(entry, entries)
    {
        mcp *server = &servers[count++];
        bool valid = cJSON_IsObject(entry) && parse_server(server, entry);

        for (size_t i = 0; valid && i + 1 < count; i++)
            valid = strcmp(servers[i].id, server->id) != 0;

        if (!valid)
        {
            mcp_manager_free_servers(servers);
            return NULL;
        }
    }

    return servers;
}

mcp *mcp_manager_get_servers(const char *config_file_path)
{
    if (config_file_path == NULL)
        return NULL;

    for (mcp *server = active_servers; server != NULL && server->name != NULL; server++)
    {
        refresh_process_state(server);

        if (server->is_running)
            return NULL;
    }

    cJSON *root = load_json_file(config_file_path);
    const cJSON *entries = cJSON_GetObjectItemCaseSensitive(root, "servers");
    mcp *servers = cJSON_IsObject(entries) ? build_registry(entries) : NULL;

    cJSON_Delete(root);

    if (servers == NULL)
        return NULL;

    mcp_manager_free_servers(active_servers);
    active_servers = servers;

    return active_servers;
}

void mcp_manager_free_servers(mcp *servers)
{
    if (servers == NULL)
        return;

    for (mcp *server = servers; server->name != NULL; server++)
    {
        shutdown_server(server);

        free(server->id);
        free(server->name);
        free(server->description);
        free(server->transport);
        free(server->command);

        cJSON_Delete(server->capabilities);
        cJSON_Delete(server->args);
        cJSON_Delete(server->env);
    }

    if (servers == active_servers)
        active_servers = NULL;

    free(servers);
}

static void close_pipe(int descriptors[2])
{
    for (int i = 0; i < 2; i++)
    {
        if (descriptors[i] >= 0)
            close(descriptors[i]);
    }
}

static bool create_pipe(int descriptors[2])
{
    int original[2];

    if (pipe(original) == -1)
        return false;

    descriptors[0] = fcntl(original[0], F_DUPFD_CLOEXEC, 3);
    descriptors[1] = fcntl(original[1], F_DUPFD_CLOEXEC, 3);

    close_pipe(original);

    if (descriptors[0] >= 0 && descriptors[1] >= 0)
        return true;

    close_pipe(descriptors);

    return false;
}

static void ignore_broken_pipe_signal(void)
{
    struct sigaction current;

    if (sigaction(SIGPIPE, NULL, &current) == 0 && current.sa_handler == SIG_DFL)
        signal(SIGPIPE, SIG_IGN);
}

static char **build_argument_list(const mcp *server)
{
    size_t count = (size_t)cJSON_GetArraySize(server->args);
    char **argv = calloc(count + 2, sizeof(char *));

    if (argv == NULL)
        return NULL;

    argv[0] = server->command;

    size_t index = 1;
    const cJSON *argument = NULL;

    cJSON_ArrayForEach(argument, server->args)
        argv[index++] = argument->valuestring;

    return argv;
}

static void run_child(const mcp *server, char **argv, int input_fd, int output_fd)
{
    signal(SIGPIPE, SIG_DFL);

    if (dup2(input_fd, STDIN_FILENO) == -1 || dup2(output_fd, STDOUT_FILENO) == -1)
        _exit(127);

    const cJSON *variable = NULL;

    cJSON_ArrayForEach(variable, server->env)
    {
        if (setenv(variable->string, variable->valuestring, 1) == -1)
            _exit(127);
    }

    execvp(server->command, argv);
    _exit(127);
}

int mcp_manager_start_server(const char *id)
{
    mcp *server = find_server(id);

    if (server == NULL || !server->enabled || strcmp(server->transport, "stdio") != 0)
        return -1;

    refresh_process_state(server);

    if (server->is_running)
        return 0;

    char **argv = build_argument_list(server);
    int input_pipe[2] = { -1, -1 };
    int output_pipe[2] = { -1, -1 };
    pid_t pid = -1;

    ignore_broken_pipe_signal();

    if (argv != NULL && create_pipe(input_pipe) && create_pipe(output_pipe) &&
        fcntl(input_pipe[1], F_SETFL, O_NONBLOCK) != -1)
    {
        pid = fork();
    }

    if (pid == 0)
        run_child(server, argv, input_pipe[0], output_pipe[1]);

    free(argv);

    if (pid == -1)
    {
        close_pipe(input_pipe);
        close_pipe(output_pipe);
        return -1;
    }

    close(input_pipe[0]);
    close(output_pipe[1]);

    server->pid = pid;
    server->stdin_fd = input_pipe[1];
    server->stdout_fd = output_pipe[0];
    server->is_running = true;

    return 0;
}

int mcp_manager_stop_server(const char *id)
{
    mcp *server = find_server(id);

    if (server == NULL)
        return -1;

    shutdown_server(server);

    return 0;
}

cJSON *mcp_manager_get_status(const char *id)
{
    mcp *server = find_server(id);

    if (server == NULL)
        return NULL;

    refresh_process_state(server);

    cJSON *status = cJSON_CreateObject();

    if (status == NULL)
        return NULL;

    cJSON_AddStringToObject(status, "id", server->id);
    cJSON_AddStringToObject(status, "transport", server->transport);
    cJSON_AddStringToObject(status, "description", server->description);
    cJSON_AddItemToObject(status, "capabilities", cJSON_Duplicate(server->capabilities, 1));
    cJSON_AddBoolToObject(status, "enabled", server->enabled);
    cJSON_AddBoolToObject(status, "is_running", server->is_running);
    cJSON_AddNumberToObject(status, "tool_count", cJSON_GetArraySize(server->tools));

    return status;
}

cJSON *mcp_manager_get_tools(const char *id)
{
    if (mcp_manager_start_server(id) != 0)
        return NULL;

    mcp *server = find_server(id);

    if (!server->tools_initialized)
    {
        cJSON *tools = initialize_connection(server) ? fetch_all_tools(server) : NULL;

        if (tools == NULL)
        {
            shutdown_server(server);
            return NULL;
        }

        server->tools = tools;
        server->tools_initialized = true;
    }

    return cJSON_Duplicate(server->tools, 1);
}

static bool has_tool(const cJSON *tools, const char *tool_name)
{
    const cJSON *tool = NULL;

    cJSON_ArrayForEach(tool, tools)
    {
        const char *name = get_string(tool, "name");

        if (name != NULL && strcmp(name, tool_name) == 0)
            return true;
    }

    return false;
}

static cJSON *create_call_params(const char *tool_name, const cJSON *arguments)
{
    cJSON *params = cJSON_CreateObject();

    if (params == NULL)
        return NULL;

    cJSON *copy = copy_or_create(arguments, false);

    if (!cJSON_AddStringToObject(params, "name", tool_name) || copy == NULL)
    {
        cJSON_Delete(copy);
        cJSON_Delete(params);
        return NULL;
    }

    cJSON_AddItemToObject(params, "arguments", copy);

    return params;
}

static char *extract_text(const cJSON *result)
{
    const cJSON *content = cJSON_GetObjectItemCaseSensitive(result, "content");
    const cJSON *item = NULL;
    size_t length = 0;

    if (!cJSON_IsArray(content) || content->child == NULL ||
        cJSON_GetObjectItemCaseSensitive(result, "structuredContent") != NULL)
        return cJSON_PrintUnformatted(result);

    cJSON_ArrayForEach(item, content)
    {
        const char *type = get_string(item, "type");
        const char *text = get_string(item, "text");

        if (type == NULL || strcmp(type, "text") != 0 || text == NULL)
            return cJSON_PrintUnformatted(result);

        length += strlen(text) + 1;
    }

    char *joined = malloc(length);

    if (joined == NULL)
        return NULL;

    char *end = joined;

    cJSON_ArrayForEach(item, content)
    {
        const char *text = get_string(item, "text");
        size_t size = strlen(text);

        if (item != content->child)
            *end++ = '\n';

        memcpy(end, text, size);
        end += size;
    }

    *end = '\0';

    return joined;
}

static tool_result convert_response(const cJSON *response)
{
    const cJSON *error = cJSON_GetObjectItemCaseSensitive(response, "error");

    if (error != NULL)
    {
        const cJSON *code = cJSON_GetObjectItemCaseSensitive(error, "code");
        const char *message = get_string(error, "message");
        bool bad_arguments = cJSON_IsNumber(code) && code->valuedouble == -32602;

        return tool_result_failure(
            bad_arguments ? TOOL_INVALID_ARGUMENTS : TOOL_FAILED,
            "%s",
            message != NULL ? message : "The server returned an error");
    }

    const cJSON *result = cJSON_GetObjectItemCaseSensitive(response, "result");

    if (!cJSON_IsObject(result))
        return tool_result_failure(TOOL_FAILED, "The server sent an invalid response");

    char *text = extract_text(result);

    if (text == NULL)
        return tool_result_failure(TOOL_INTERNAL_ERROR, "Could not read the tool result");

    bool failed = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(result, "isError"));
    tool_result converted = failed ? tool_result_failure(TOOL_FAILED, "%s", text)
                                   : tool_result_success(text);

    free(text);

    return converted;
}

tool_result mcp_manager_execute_tool(const char *id, const char *tool_name, const cJSON *arguments)
{
    if (tool_name == NULL || tool_name[0] == '\0')
        return tool_result_failure(TOOL_INVALID_ARGUMENTS, "Tool name is required");

    if (arguments != NULL && !cJSON_IsObject(arguments))
        return tool_result_failure(TOOL_INVALID_ARGUMENTS, "Arguments must be a JSON object");

    mcp *server = find_server(id);

    if (server == NULL)
        return tool_result_failure(TOOL_UNKNOWN, "No MCP server with id '%s'", id != NULL ? id : "");

    cJSON *tools = mcp_manager_get_tools(id);

    if (tools == NULL)
        return tool_result_failure(TOOL_SERVER_UNAVAILABLE,
                                   "Server '%s' could not be started or initialized", server->name);

    bool found = has_tool(tools, tool_name);

    cJSON_Delete(tools);

    if (!found)
        return tool_result_failure(TOOL_UNKNOWN, "Server '%s' has no tool '%s'", server->name, tool_name);

    cJSON *params = create_call_params(tool_name, arguments);

    if (params == NULL)
        return tool_result_failure(TOOL_INTERNAL_ERROR, "Out of memory");

    cJSON *response = send_request(server, "tools/call", params);

    if (response == NULL && request_timed_out)
        return tool_result_failure(TOOL_TIMEOUT,
                                   "No reply from server '%s' after %d s; the action may have taken effect",
                                   server->name, RESPONSE_TIMEOUT_MS / 1000);

    if (response == NULL)
        return tool_result_failure(TOOL_SERVER_UNAVAILABLE,
                                   "Lost connection to server '%s'; the action may have taken effect",
                                   server->name);

    tool_result result = convert_response(response);

    cJSON_Delete(response);

    return result;
}

int mcp_engine_initialize(MCPEngine *engine, const char *config_file_path)
{
    if (engine == NULL || config_file_path == NULL)
        return -1;

    engine->config_file_path = config_file_path;
    engine->servers = mcp_manager_get_servers(config_file_path);

    return engine->servers != NULL ? 0 : -1;
}

void mcp_engine_cleanup(MCPEngine *engine)
{
    mcp_manager_free_servers(active_servers);

    if (engine != NULL)
        engine->servers = NULL;
}

cJSON *mcp_engine_get_server_info(void)
{
    if (active_servers == NULL)
        return NULL;

    cJSON *info = cJSON_CreateArray();

    for (mcp *server = active_servers; info != NULL && server->name != NULL; server++)
    {
        cJSON *status = mcp_manager_get_status(server->id);

        if (status == NULL || !cJSON_AddStringToObject(status, "name", server->name))
        {
            cJSON_Delete(status);
            cJSON_Delete(info);
            return NULL;
        }

        cJSON_AddItemToArray(info, status);
    }

    return info;
}

static mcp *find_server_by_name(const char *name, size_t length)
{
    for (mcp *server = active_servers; server != NULL && server->name != NULL; server++)
    {
        if (strlen(server->name) == length && memcmp(server->name, name, length) == 0)
            return server;
    }

    return NULL;
}

static bool add_server_prefix(cJSON *tool, const char *server_name)
{
    const char *name = get_string(tool, "name");

    if (name == NULL)
        return false;

    size_t size = strlen(server_name) + strlen(name) + 3;
    char *full_name = malloc(size);

    if (full_name == NULL)
        return false;

    snprintf(full_name, size, "%s__%s", server_name, name);

    cJSON *replacement = cJSON_CreateString(full_name);

    free(full_name);

    if (replacement == NULL)
        return false;

    return cJSON_ReplaceItemInObjectCaseSensitive(tool, "name", replacement);
}

cJSON *mcp_engine_get_tools(const char *server_name)
{
    if (server_name == NULL)
        return NULL;

    mcp *server = find_server_by_name(server_name, strlen(server_name));

    if (server == NULL)
        return NULL;

    cJSON *tools = mcp_manager_get_tools(server->id);
    cJSON *tool = NULL;

    cJSON_ArrayForEach(tool, tools)
    {
        if (!add_server_prefix(tool, server->name))
        {
            cJSON_Delete(tools);
            return NULL;
        }
    }

    return tools;
}

tool_result mcp_engine_call_tool(const char *tool_name, const cJSON *arguments)
{
    const char *separator = tool_name != NULL ? strstr(tool_name, "__") : NULL;

    if (separator == NULL)
        return tool_result_failure(TOOL_UNKNOWN,
                                   "Unknown tool '%s'; MCP tools are named server__tool",
                                   tool_name != NULL ? tool_name : "");

    mcp *server = find_server_by_name(tool_name, (size_t)(separator - tool_name));

    if (server == NULL)
        return tool_result_failure(TOOL_UNKNOWN, "No MCP server matches '%s'", tool_name);

    return mcp_manager_execute_tool(server->id, separator + 2, arguments);
}
