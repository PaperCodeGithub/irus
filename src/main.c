#include <stdio.h>
#include <stdlib.h>

#include "core/engine/engine.h"
#include "core/init/data_retrieval.h"
#include "core/IPC/connection_manager.h"
#include "core/IPC/server/server_launcher.h"
#include "core/init/config.h"


#define IRUS_PYTHON_EXECUTABLE "python3"
#define IRUS_SERVER_SCRIPT "src/IPC/connection_pool.py"
#define IRUS_SERVER_TIMEOUT 10


int main(int argc, char *argv[])
{
    cJSON *config = NULL;
    IRUSServerProcess server = {
        .pid = -1,
        .running = 0
    };

    int exit_code = EXIT_FAILURE;

    if (init_config(&config) != 0)
    {
        fprintf(stderr,
                "[IRUS] Configuration initialization failed.\n");
        goto cleanup;
    }


    /* Validate command */

    IRUSCommand command = irus_validate_command(argc, argv);


    if (command != IRUS_CMD_START)
    {
        exit_code = irus_process_command(command);
        goto cleanup;
    }

    const char *addr = irus_config_get_server_address(config);
    const int port = irus_config_get_server_port(config);

    printf("[IRUS] Launching Connection Pool...\n");

    if (irus_server_start(
            &server,
            IRUS_PYTHON_EXECUTABLE,
            IRUS_SERVER_SCRIPT
        ) != 0)
    {
        fprintf(stderr, "[IRUS] Server launch failed.\n");
        goto cleanup;
    }

    if (irus_server_wait(
            &server,
            addr,
            port,
            IRUS_SERVER_TIMEOUT
        ) != 0)
    {
        fprintf(stderr, "[IRUS] Server startup failed.\n");
        goto cleanup;
    }

    if (connect_to_server(addr, port) != 0)
    {
        fprintf(stderr, "[IRUS] Failed to connect to server.\n");
        goto cleanup;
    }

    printf("[IRUS] Connection established.\n");

    exit_code = irus_process_command(command);


cleanup:

    close_connection();

    irus_server_stop(&server);

    if (config != NULL)
        cJSON_Delete(config);

    return exit_code;
}