#define _POSIX_C_SOURCE 200809L

#include "server_launcher.h"

#include <stdio.h>
#include <unistd.h>
#include <signal.h>
#include <sys/wait.h>
#include <errno.h>
#include <string.h>
#include <sys/socket.h>
#include <netdb.h>
#include <time.h>

int irus_server_start(
    IRUSServerProcess *server,
    const char *python_path,
    const char *server_script
)
{
    if (server == NULL || python_path == NULL || server_script == NULL)
        return -1;

    server->pid = -1;
    server->running = 0;

    pid_t pid = fork();

    if (pid < 0)
    {
        perror("[IRUS] process creation failed");
        return -1;
    }

    if (pid == 0)
    {
        execlp(
            python_path,
            python_path,
            server_script,
            (char *)NULL
        );

        perror("[IRUS] server execution failed");
        _exit(127);
    }

    server->pid = pid;
    server->running = 1;

    printf("[IRUS] server process launched (PID: %ld).\n",
           (long)pid);

    return 0;
}


int irus_server_wait(
    IRUSServerProcess *server,
    const char *address,
    int port,
    int timeout_seconds
)
{
    if (server == NULL || !server->running ||
        address == NULL || port < 1 || port > 65535 ||
        timeout_seconds < 1)
        return -1;

    struct addrinfo hints = {0};
    struct addrinfo *result = NULL;

    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;

    char port_string[6];
    snprintf(port_string, sizeof(port_string), "%d", port);

    if (getaddrinfo(address, port_string, &hints, &result) != 0)
        return -1;

    printf("[IRUS] Waiting for server");

    int ready = 0;

    for (int attempt = 0; attempt < timeout_seconds * 10; attempt++)
    {
        int status;
        pid_t child = waitpid(server->pid, &status, WNOHANG);

        if (child == server->pid || (child < 0 && errno != EINTR))
        {
            server->pid = -1;
            server->running = 0;
            break;
        }

        for (struct addrinfo *entry = result;
             entry != NULL;
             entry = entry->ai_next)
        {
            int sock = socket(
                entry->ai_family,
                entry->ai_socktype,
                entry->ai_protocol
            );

            if (sock < 0)
                continue;

            if (connect(sock, entry->ai_addr, entry->ai_addrlen) == 0)
            {
                close(sock);
                ready = 1;
                break;
            }

            close(sock);
        }

        if (ready)
            break;

        printf(".");
        fflush(stdout);

        struct timespec delay = {
            .tv_sec = 0,
            .tv_nsec = 100000000
        };

        nanosleep(&delay, NULL);
    }

    freeaddrinfo(result);

    printf("\n");

    if (!ready)
    {
        printf("[IRUS] server failed to become ready.\n");
        return -1;
    }

    printf("[IRUS] server is ready.\n");

    return 0;
}


void irus_server_stop(IRUSServerProcess *server)
{
    if (server == NULL || !server->running)
        return;

    if (kill(server->pid, SIGTERM) < 0 && errno != ESRCH)
    {
        perror("[IRUS] Failed to stop server");
        return;
    }

    int status;

    while (waitpid(server->pid, &status, 0) < 0)
    {
        if (errno == EINTR)
            continue;

        break;
    }

    server->pid = -1;
    server->running = 0;

    printf("[IRUS] server stopped.\n");
}