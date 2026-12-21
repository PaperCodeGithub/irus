#ifndef IRUS_SERVER_LAUNCHER_H
#define IRUS_SERVER_LAUNCHER_H

#include <sys/types.h>

typedef struct
{
    pid_t pid;
    int running;
    
} IRUSServerProcess;

int irus_server_start(
    IRUSServerProcess *server,
    const char *python_path,
    const char *server_script
);

int irus_server_wait(
    IRUSServerProcess *server,
    const char *address,
    int port,
    int timeout_seconds
);

void irus_server_stop(IRUSServerProcess *server);

#endif