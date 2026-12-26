
#define _POSIX_C_SOURCE 200809L

#include "system.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <limits.h>
#include <ctype.h>

#include <sys/types.h>
#include <sys/wait.h>
#include <sys/poll.h>
#include <signal.h>
#include <fcntl.h>
#include <errno.h>

#define IRUS_SHELL_TIMEOUT 10
#define IRUS_MAX_PROCESSES 64
#define IRUS_MAX_OUTPUT (16 * 1024 * 1024)

typedef struct
{
    pid_t pid;
    char command[256];
} IRUSProcess;

static IRUSProcess processes[IRUS_MAX_PROCESSES];
static size_t process_count = 0;

static int approval_granted = 0;
static char previous_directory[PATH_MAX] = "";

void approve_next_shell_command(void)
{
    approval_granted = 1;
}

/* ---------------------------------------------------------
 * Output management
 * --------------------------------------------------------- */

static int append_output(
    char **output,
    size_t *length,
    size_t *capacity,
    const char *data,
    size_t data_length
)
{
    if (*length > IRUS_MAX_OUTPUT ||
        data_length > IRUS_MAX_OUTPUT - *length)
        return -1;

    size_t required = *length + data_length + 1;

    if (required > *capacity)
    {
        size_t new_capacity = *capacity ? *capacity : 4096;

        while (new_capacity < required)
        {
            if (new_capacity > IRUS_MAX_OUTPUT / 2)
            {
                new_capacity = IRUS_MAX_OUTPUT + 1;
                break;
            }

            new_capacity *= 2;
        }

        if (new_capacity > IRUS_MAX_OUTPUT + 1)
            return -1;

        char *new_output = realloc(*output, new_capacity);

        if (new_output == NULL)
            return -1;

        *output = new_output;
        *capacity = new_capacity;
    }

    memcpy(*output + *length, data, data_length);

    *length += data_length;
    (*output)[*length] = '\0';

    return 0;
}

static int set_result(char **result, const char *message)
{
    *result = strdup(message);

    return *result == NULL ? -1 : 0;
}

/* ---------------------------------------------------------
 * Current time
 * --------------------------------------------------------- */

int get_current_time(char *result, size_t result_size)
{
    if (result == NULL || result_size == 0)
        return -1;

    time_t current_time = time(NULL);
    struct tm *local_time = localtime(&current_time);

    if (local_time == NULL)
        return -1;

    if (strftime(
        result,
        result_size,
        "%Y-%m-%d %H:%M:%S",
        local_time
    ) == 0)
        return -1;

    return 0;
}

/* ---------------------------------------------------------
 * Security classification
 * --------------------------------------------------------- */

/*
 * This is a conservative command classifier, not a sandbox.
 * It examines command positions and shell operations.
 */

static int is_dangerous_command(const char *command)
{
    static const char *dangerous[] =
    {
        "rm", "rmdir", "mv",
        "dd", "mkfs", "fdisk", "parted",
        "wipefs", "shred", "truncate",
        "shutdown", "reboot", "poweroff",
        "kill", "killall", "pkill",
        "chmod", "chown", "chgrp",
        "sudo", "tee"
    };

    const char *base = strrchr(command, '/');
    base = base ? base + 1 : command;

    for (size_t i = 0; i < sizeof(dangerous) / sizeof(dangerous[0]); i++)
    {
        if (strcmp(base, dangerous[i]) == 0)
            return 1;
    }

    return 0;
}

int shell_command_requires_approval(const char *command)
{
    if (command == NULL)
        return 0;

    char token[256];
    size_t token_length = 0;

    int expecting_command = 1;
    int single_quote = 0;
    int double_quote = 0;
    int escaped = 0;

    for (const char *p = command; ; p++)
    {
        char c = *p;

        if (escaped)
        {
            if (token_length < sizeof(token) - 1)
                token[token_length++] = c;

            escaped = 0;
            continue;
        }

        if (c == '\\' && !single_quote)
        {
            escaped = 1;
            continue;
        }

        if (c == '\'' && !double_quote)
        {
            single_quote = !single_quote;
            continue;
        }

        if (c == '"' && !single_quote)
        {
            double_quote = !double_quote;
            continue;
        }

        if (!single_quote && !double_quote)
        {
            if (c == '$' && p[1] == '(')
                return 1;

            if (c == '`' || c == '>')
                return 1;

            if (c == ';' || c == '|' || c == '&' || c == '\n')
            {
                if (token_length > 0)
                {
                    token[token_length] = '\0';

                    if (expecting_command &&
                        is_dangerous_command(token))
                        return 1;

                    token_length = 0;
                }

                expecting_command = 1;
                continue;
            }

            if (isspace((unsigned char)c) || c == '\0')
            {
                if (token_length > 0)
                {
                    token[token_length] = '\0';

                    if (expecting_command)
                    {
                        if (is_dangerous_command(token))
                            return 1;

                        expecting_command = 0;
                    }

                    token_length = 0;
                }

                if (c == '\0')
                    break;

                continue;
            }
        }

        if (token_length < sizeof(token) - 1)
            token[token_length++] = c;

        if (c == '\0')
            break;
    }

    return 0;
}

/* ---------------------------------------------------------
 * Persistent working directory
 * --------------------------------------------------------- */

static int handle_cd(const char *command, char **result)
{
    char path[PATH_MAX];

    const char *argument = command + 2;

    while (isspace((unsigned char)*argument))
        argument++;

    if (*argument == '\0')
    {
        argument = getenv("HOME");

        if (argument == NULL)
            return set_result(result, "HOME is not set");
    }

    if (strcmp(argument, "-") == 0)
    {
        if (previous_directory[0] == '\0')
            return set_result(result, "Previous directory unavailable");

        argument = previous_directory;
    }

    size_t length = strlen(argument);

    while (length > 0 && isspace((unsigned char)argument[length - 1]))
        length--;

    if (length >= sizeof(path))
        return set_result(result, "Directory path too long");

    memcpy(path, argument, length);
    path[length] = '\0';

    if (strpbrk(path, ";|&><`$\n") != NULL)
        return set_result(result, "Invalid cd argument");

    length = strlen(path);

    if (length >= 2 &&
        ((path[0] == '"' && path[length - 1] == '"') ||
         (path[0] == '\'' && path[length - 1] == '\'')))
    {
        memmove(path, path + 1, length - 2);
        path[length - 2] = '\0';
    }

    char old_directory[PATH_MAX];

    if (getcwd(old_directory, sizeof(old_directory)) == NULL)
        return set_result(result, "Unable to determine current directory");

    if (chdir(path) != 0)
    {
        char message[512];

        snprintf(
            message,
            sizeof(message),
            "cd failed: %s",
            strerror(errno)
        );

        return set_result(result, message);
    }

    if (getcwd(path, sizeof(path)) == NULL)
        return set_result(result, "Unable to determine new directory");

    snprintf(
        previous_directory,
        sizeof(previous_directory),
        "%s",
        old_directory
    );

    return set_result(result, path);
}

/* ---------------------------------------------------------
 * Persistent environment
 * --------------------------------------------------------- */

static int handle_export(const char *command, char **result)
{
    const char *argument = command + 6;

    while (isspace((unsigned char)*argument))
        argument++;

    const char *equals = strchr(argument, '=');

    if (equals == NULL || equals == argument)
        return set_result(result, "Expected export NAME=value");

    size_t name_length = (size_t)(equals - argument);

    if (!(isalpha((unsigned char)argument[0]) || argument[0] == '_'))
        return set_result(result, "Invalid environment variable name");

    for (size_t i = 1; i < name_length; i++)
    {
        if (!(isalnum((unsigned char)argument[i]) ||
              argument[i] == '_'))
            return set_result(result, "Invalid environment variable name");
    }

    char *name = strndup(argument, name_length);

    if (name == NULL)
        return -1;

    int status = setenv(name, equals + 1, 1);
    free(name);

    if (status != 0)
    {
        char message[256];

        snprintf(
            message,
            sizeof(message),
            "export failed: %s",
            strerror(errno)
        );

        return set_result(result, message);
    }

    return set_result(result, "Environment variable updated");
}

static int is_standalone_command(const char *command)
{
    return strpbrk(command, ";|&><`$\n") == NULL;
}

/* ---------------------------------------------------------
 * Background process management
 * --------------------------------------------------------- */

static int register_process(pid_t pid, const char *command)
{
    if (process_count >= IRUS_MAX_PROCESSES)
        return -1;

    processes[process_count].pid = pid;

    snprintf(
        processes[process_count].command,
        sizeof(processes[process_count].command),
        "%s",
        command
    );

    process_count++;

    return 0;
}

static void clean_processes(void)
{
    size_t index = 0;

    while (index < process_count)
    {
        int status;

        pid_t result = waitpid(
            processes[index].pid,
            &status,
            WNOHANG
        );

        if (result == processes[index].pid ||
            (result < 0 && errno == ECHILD))
        {
            processes[index] = processes[process_count - 1];
            process_count--;
        }
        else
        {
            index++;
        }
    }
}

static int list_processes(char **result)
{
    clean_processes();

    char *output = NULL;
    size_t length = 0;
    size_t capacity = 0;

    const char *header = "PID\tCOMMAND\n";

    if (append_output(
        &output,
        &length,
        &capacity,
        header,
        strlen(header)
    ) != 0)
        goto failure;

    for (size_t i = 0; i < process_count; i++)
    {
        char line[512];

        int line_length = snprintf(
            line,
            sizeof(line),
            "%ld\t%s\n",
            (long)processes[i].pid,
            processes[i].command
        );

        if (line_length < 0 ||
            (size_t)line_length >= sizeof(line) ||
            append_output(
                &output,
                &length,
                &capacity,
                line,
                (size_t)line_length
            ) != 0)
            goto failure;
    }

    *result = output;
    return 0;

failure:
    free(output);
    return -1;
}

static int terminate_process(const cJSON *arguments, char **result)
{
    const cJSON *pid_item = cJSON_GetObjectItemCaseSensitive(
        arguments,
        "pid"
    );

    if (!cJSON_IsNumber(pid_item) ||
        pid_item->valuedouble <= 0 ||
        pid_item->valuedouble > INT_MAX ||
        pid_item->valuedouble != (double)pid_item->valueint)
        return set_result(result, "Invalid PID");

    pid_t pid = (pid_t)pid_item->valueint;

    for (size_t i = 0; i < process_count; i++)
    {
        if (processes[i].pid == pid)
        {
            if (kill(pid, SIGTERM) != 0)
            {
                char message[256];

                snprintf(
                    message,
                    sizeof(message),
                    "Unable to terminate process: %s",
                    strerror(errno)
                );

                return set_result(result, message);
            }

            char message[128];

            snprintf(
                message,
                sizeof(message),
                "Termination requested for PID %ld",
                (long)pid
            );

            return set_result(result, message);
        }
    }

    return set_result(result, "PID is not managed by IRUS");
}

static int start_background_process(
    const char *command,
    char **result
)
{
    clean_processes();

    if (process_count >= IRUS_MAX_PROCESSES)
        return set_result(result, "Background process limit reached");

    pid_t pid = fork();

    if (pid < 0)
        return set_result(result, "Unable to create process");

    if (pid == 0)
    {
        setsid();

        int null_fd = open("/dev/null", O_RDWR);

        if (null_fd >= 0)
        {
            dup2(null_fd, STDIN_FILENO);
            dup2(null_fd, STDOUT_FILENO);
            dup2(null_fd, STDERR_FILENO);

            if (null_fd > STDERR_FILENO)
                close(null_fd);
        }

        execl(
            "/bin/sh",
            "sh",
            "-c",
            command,
            (char *)NULL
        );

        _exit(127);
    }

    if (register_process(pid, command) != 0)
    {
        kill(pid, SIGTERM);
        waitpid(pid, NULL, 0);

        return set_result(result, "Unable to track background process");
    }

    char message[128];

    snprintf(
        message,
        sizeof(message),
        "Started background process. PID: %ld",
        (long)pid
    );

    return set_result(result, message);
}

/* ---------------------------------------------------------
 * Foreground command execution
 * --------------------------------------------------------- */

static int run_foreground_command(
    const char *command,
    char **result
)
{
    int output_pipe[2];

    if (pipe(output_pipe) != 0)
        return set_result(result, "Unable to create output pipe");

    pid_t pid = fork();

    if (pid < 0)
    {
        close(output_pipe[0]);
        close(output_pipe[1]);

        return set_result(result, "Unable to create process");
    }

    if (pid == 0)
    {
        close(output_pipe[0]);
        setpgid(0, 0);

        if (dup2(output_pipe[1], STDOUT_FILENO) < 0 ||
            dup2(output_pipe[1], STDERR_FILENO) < 0)
            _exit(126);

        close(output_pipe[1]);

        execl(
            "/bin/sh",
            "sh",
            "-c",
            command,
            (char *)NULL
        );

        _exit(127);
    }

    close(output_pipe[1]);
    setpgid(pid, pid);

    int flags = fcntl(output_pipe[0], F_GETFL, 0);

    if (flags < 0 ||
        fcntl(output_pipe[0], F_SETFL, flags | O_NONBLOCK) < 0)
    {
        kill(-pid, SIGKILL);
        close(output_pipe[0]);
        waitpid(pid, NULL, 0);

        return set_result(result, "Unable to configure output pipe");
    }

    char *output = NULL;
    size_t length = 0;
    size_t capacity = 0;

    int pipe_open = 1;
    int child_finished = 0;
    int timed_out = 0;
    int output_error = 0;
    int execution_error = 0;
    int status = 0;

    struct timespec start;

    if (clock_gettime(CLOCK_MONOTONIC, &start) != 0)
    {
        kill(-pid, SIGKILL);
        close(output_pipe[0]);
        waitpid(pid, NULL, 0);

        return set_result(result, "Unable to start execution timer");
    }

    while (pipe_open || !child_finished)
    {
        struct timespec now;

        if (clock_gettime(CLOCK_MONOTONIC, &now) != 0)
        {
            execution_error = 1;
            kill(-pid, SIGKILL);
            break;
        }

        double elapsed =
            (now.tv_sec - start.tv_sec) +
            (now.tv_nsec - start.tv_nsec) / 1000000000.0;

        if (elapsed >= IRUS_SHELL_TIMEOUT &&
            (pipe_open || !child_finished))
        {
            timed_out = 1;
            kill(-pid, SIGKILL);
        }

        if (pipe_open)
        {
            struct pollfd pfd = {
                .fd = output_pipe[0],
                .events = POLLIN | POLLHUP
            };

            int poll_status = poll(&pfd, 1, 100);

            if (poll_status < 0 && errno != EINTR)
            {
                execution_error = 1;
                kill(-pid, SIGKILL);
                break;
            }

            if (poll_status > 0)
            {
                char buffer[4096];
                ssize_t bytes;

                while ((bytes = read(
                    output_pipe[0],
                    buffer,
                    sizeof(buffer)
                )) > 0)
                {
                    if (append_output(
                        &output,
                        &length,
                        &capacity,
                        buffer,
                        (size_t)bytes
                    ) != 0)
                    {
                        output_error = 1;
                        kill(-pid, SIGKILL);
                        break;
                    }
                }

                if (bytes == 0 ||
                    (bytes < 0 &&
                     errno != EAGAIN &&
                     errno != EWOULDBLOCK &&
                     errno != EINTR))
                {
                    close(output_pipe[0]);
                    pipe_open = 0;
                }
            }
        }
        else if (!child_finished)
        {
            poll(NULL, 0, 100);
        }

        if (!child_finished)
        {
            pid_t wait_status = waitpid(pid, &status, WNOHANG);

            if (wait_status == pid)
                child_finished = 1;
            else if (wait_status < 0 && errno != EINTR)
            {
                execution_error = 1;
                break;
            }
        }

        if ((timed_out || output_error || execution_error) &&
            child_finished)
        {
            if (pipe_open)
            {
                close(output_pipe[0]);
                pipe_open = 0;
            }

            break;
        }
    }

    if (pipe_open)
        close(output_pipe[0]);

    if (!child_finished)
    {
        kill(-pid, SIGKILL);

        while (waitpid(pid, &status, 0) < 0 && errno == EINTR)
            ;
    }

    if (output == NULL)
    {
        output = strdup("");

        if (output == NULL)
            return -1;
    }

    const char *message;

    if (timed_out)
        message = "\n[command timed out]";
    else if (output_error)
        message = "\n[output limit exceeded]";
    else if (execution_error)
        message = "\n[execution error]";
    else if (WIFEXITED(status))
    {
        char exit_info[64];

        snprintf(
            exit_info,
            sizeof(exit_info),
            "\n[exit code: %d]",
            WEXITSTATUS(status)
        );

        if (append_output(
            &output,
            &length,
            &capacity,
            exit_info,
            strlen(exit_info)
        ) != 0)
        {
            free(output);
            return set_result(result, "Output limit exceeded");
        }

        *result = output;

        return WEXITSTATUS(status) == 0 ? 0 : -1;
    }
    else if (WIFSIGNALED(status))
    {
        char exit_info[64];

        snprintf(
            exit_info,
            sizeof(exit_info),
            "\n[terminated by signal: %d]",
            WTERMSIG(status)
        );

        if (append_output(
            &output,
            &length,
            &capacity,
            exit_info,
            strlen(exit_info)
        ) != 0)
        {
            free(output);
            return set_result(result, "Output limit exceeded");
        }

        *result = output;
        return -1;
    }
    else
        message = "\n[execution status unknown]";

    append_output(
        &output,
        &length,
        &capacity,
        message,
        strlen(message)
    );

    *result = output;

    return -1;
}

/* ---------------------------------------------------------
 * Shell tool entry point
 * --------------------------------------------------------- */

int execute_shell_command(
    const cJSON *arguments,
    char **result
)
{
    if (result == NULL)
        return -1;

    *result = NULL;

    if (!cJSON_IsObject(arguments))
        return set_result(result, "Invalid shell arguments");

    const cJSON *action_item = cJSON_GetObjectItemCaseSensitive(
        arguments,
        "action"
    );

    const char *action = cJSON_IsString(action_item)
        ? action_item->valuestring
        : "run";

    if (strcmp(action, "list_processes") == 0)
    {
        approval_granted = 0;
        return list_processes(result);
    }

    if (strcmp(action, "terminate_process") == 0)
    {
        if (!approval_granted)
            return set_result(result, "Operation not authorized");

        approval_granted = 0;

        return terminate_process(arguments, result);
    }

    if (strcmp(action, "run") != 0)
    {
        approval_granted = 0;
        return set_result(result, "Unknown shell action");
    }

    const cJSON *command_item = cJSON_GetObjectItemCaseSensitive(
        arguments,
        "command"
    );

    if (!cJSON_IsString(command_item) ||
        command_item->valuestring == NULL ||
        command_item->valuestring[0] == '\0')
    {
        approval_granted = 0;
        return set_result(result, "Invalid or empty command");
    }

    const char *command = command_item->valuestring;

    if (shell_command_requires_approval(command))
    {
        if (!approval_granted)
            return set_result(result, "Operation not authorized");

        approval_granted = 0;
    }
    else
    {
        approval_granted = 0;
    }

    if (is_standalone_command(command))
    {
        if (strncmp(command, "cd", 2) == 0 &&
            (command[2] == '\0' ||
             isspace((unsigned char)command[2])))
            return handle_cd(command, result);

        if (strncmp(command, "export", 6) == 0 &&
            (command[6] == '\0' ||
             isspace((unsigned char)command[6])))
            return handle_export(command, result);
    }

    const cJSON *background_item = cJSON_GetObjectItemCaseSensitive(
        arguments,
        "background"
    );

    if (cJSON_IsTrue(background_item))
        return start_background_process(command, result);

    return run_foreground_command(command, result);
}
