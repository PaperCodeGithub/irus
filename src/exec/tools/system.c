#define _POSIX_C_SOURCE 200809L


#include "system.h"
#include <cjson/cJSON.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include <sys/types.h>
#include <sys/wait.h>
#include <sys/poll.h>
#include <signal.h>
#include <fcntl.h>
#include <errno.h>

#define IRUS_SHELL_TIMEOUT 10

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

int execute_shell_command(
    const cJSON *arguments,
    char *result,
    size_t result_size
)
{
    if (!cJSON_IsObject(arguments) || result == NULL || result_size == 0)
        return -1;

    result[0] = '\0';

    const cJSON *command = cJSON_GetObjectItemCaseSensitive(
        arguments, "command"
    );

    if (!cJSON_IsString(command) ||
        command->valuestring == NULL ||
        command->valuestring[0] == '\0')
        return -1;

    int output_pipe[2];

    if (pipe(output_pipe) < 0)
        return -1;

    pid_t pid = fork();

    if (pid < 0)
    {
        close(output_pipe[0]);
        close(output_pipe[1]);
        return -1;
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
            command->valuestring,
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
        kill(pid, SIGKILL);
        close(output_pipe[0]);
        waitpid(pid, NULL, 0);
        return -1;
    }

    size_t total = 0;
    int truncated = 0;
    int pipe_open = 1;
    int child_finished = 0;
    int timed_out = 0;
    int status = 0;

    struct timespec start;
    clock_gettime(CLOCK_MONOTONIC, &start);

    while (pipe_open || !child_finished)
    {
        struct timespec now;
        clock_gettime(CLOCK_MONOTONIC, &now);

        double elapsed =
            (now.tv_sec - start.tv_sec) +
            (now.tv_nsec - start.tv_nsec) / 1000000000.0;

        if (elapsed >= IRUS_SHELL_TIMEOUT)
        {
            timed_out = 1;
            kill(-pid, SIGKILL);
            kill(pid, SIGKILL);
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
                kill(-pid, SIGKILL);
                kill(pid, SIGKILL);
                break;
            }

            if (poll_status > 0)
            {
                char buffer[1024];
                ssize_t bytes;

                while ((bytes = read(
                    output_pipe[0],
                    buffer,
                    sizeof(buffer)
                )) > 0)
                {
                    size_t available = result_size - total - 1;
                    size_t copy_length = (size_t)bytes;

                    if (copy_length > available)
                    {
                        copy_length = available;
                        truncated = 1;
                    }

                    if (copy_length > 0)
                    {
                        memcpy(result + total, buffer, copy_length);
                        total += copy_length;
                        result[total] = '\0';
                    }

                    if (copy_length < (size_t)bytes)
                        truncated = 1;
                }

                if (bytes == 0 ||
                    (bytes < 0 &&
                     errno != EAGAIN &&
                     errno != EWOULDBLOCK &&
                     errno != EINTR))
                {
                    pipe_open = 0;
                    close(output_pipe[0]);
                }
            }
        }

        if (!child_finished)
        {
            pid_t wait_status = waitpid(pid, &status, WNOHANG);

            if (wait_status == pid)
                child_finished = 1;
            else if (wait_status < 0 && errno != EINTR)
                break;
        }

        if (timed_out && child_finished)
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
        kill(pid, SIGKILL);

        while (waitpid(pid, &status, 0) < 0 && errno == EINTR)
            ;
    }

    if (truncated && total < result_size - 1)
    {
        const char *message = "\n[output truncated]";
        size_t length = strlen(message);
        size_t available = result_size - total - 1;

        if (length > available)
            length = available;

        memcpy(result + total, message, length);
        total += length;
        result[total] = '\0';
    }

    if (timed_out)
    {
        const char *message = "\n[command timed out]";
        size_t length = strlen(message);
        size_t available = result_size - total - 1;

        if (length > available)
            length = available;

        memcpy(result + total, message, length);
        result[total + length] = '\0';

        return -1;
    }

    if (WIFEXITED(status))
    {
        char exit_info[64];

        snprintf(
            exit_info,
            sizeof(exit_info),
            "\n[exit code: %d]",
            WEXITSTATUS(status)
        );

        size_t length = strlen(exit_info);
        size_t available = result_size - total - 1;

        if (length > available)
            length = available;

        memcpy(result + total, exit_info, length);
        result[total + length] = '\0';

        return 0;
    }

    return -1;
}
