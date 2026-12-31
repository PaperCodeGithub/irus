
#include <stdio.h>
#include <stdlib.h>

#include "core/engine/engine.h"
#include "core/init/data_retrieval.h"
#include "core/IPC/connection_manager.h"
#include "core/IPC/server/server_launcher.h"
#include "core/init/config.h"
#include "core/IPC/server/server_init.h"
#include "mcp/mcp_manager.h"

#define IRUS_PYTHON_EXECUTABLE "python3"
#define IRUS_SERVER_SCRIPT "src/IPC/connection_pool.py"
#define IRUS_SERVER_TIMEOUT 10

#define IRUS_TOOLS_CONFIG "config/tools.json"
#define IRUS_MCP_CONFIG "config/mcp/mcp.json"

int main(int argc, char *argv[])
{
    cJSON *config = NULL;

    IRUSServerProcess server = {
        .pid = -1,
        .running = 0
    };

    MCPEngine mcp_engine = {0};
    int mcp_initialized = 0;

    int exit_code = EXIT_FAILURE;

    /* Validate configs */
    if (init_config(&config) != 0)
    {
        fprintf(stderr,
                "[IRUS] configuration initialization failed.\n");
        goto cleanup;
    }

    const char *input = irus_config_get_input(config);

    /* Validate command */

    IRUSCommand command = irus_validate_command(argc, argv);

    if (command != IRUS_CMD_START)
    {
        exit_code = irus_process_command(command, input);
        goto cleanup;
    }

    /* Initialize MCP Engine */

    printf("[IRUS] initializing MCP engine...\n");

    if (mcp_engine_initialize(
            &mcp_engine,
            IRUS_MCP_CONFIG
        ) != 0)
    {
        fprintf(stderr, "[IRUS] MCP initialization failed.\n");
        goto cleanup;
    }

    mcp_initialized = 1;


    /* Start Python server */

    const char *addr = irus_config_get_server_address(config);
    const int port = irus_config_get_server_port(config);

    printf("[IRUS] launching connection pool...\n");

    if (irus_server_start(
            &server,
            IRUS_PYTHON_EXECUTABLE,
            IRUS_SERVER_SCRIPT
        ) != 0)
    {
        fprintf(stderr, "[IRUS] server launch failed.\n");
        goto cleanup;
    }

    if (irus_server_wait(&server, addr, port, IRUS_SERVER_TIMEOUT) != 0)
    {
        fprintf(stderr, "[IRUS] server startup failed.\n");
        goto cleanup;
    }

    if (connect_to_server(addr, port) != 0)
    {
        fprintf(stderr, "[IRUS] failed to connect to server.\n");
        goto cleanup;
    }

    printf("[IRUS] connection established.\n");

    /* Initialize Model Engine */

    if (initialize_model_engine(config, IRUS_TOOLS_CONFIG) != 0)
    {
        fprintf(stderr,
                "[IRUS] model engine initialization failed.\n");
        goto cleanup;
    }

    printf("[IRUS] model engine initialized.\n");

    exit_code = irus_process_command(command, input);

cleanup:

    close_connection();

    irus_server_stop(&server);

    if (mcp_initialized)
        mcp_engine_cleanup(&mcp_engine);

    if (config != NULL)
        cJSON_Delete(config);

    return exit_code;
}
