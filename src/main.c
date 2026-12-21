#include <stdio.h>
#include <stdlib.h>

#include "core/engine/engine.h"
#include "core/init/data_retrieval.h"
#include "core/IPC/connection_manager.h"
#include "core/init/config.h"

int main(int argc, char *argv[])
{
    cJSON *config = NULL;

    if (init_config(&config) != 0)
    {
        fprintf(stderr,
                "[IRUS] Configuration initialization failed.\n");
        return EXIT_FAILURE;
    }

    const char *addr = irus_config_get_server_address(config);
    const int port = irus_config_get_server_port(config);

    if(connect_to_server(addr, port) != 0){
        printf("[IRUS] failed to connect with server");
        return -1;
    }

    IRUSCommand command = irus_validate_command(argc, argv);

    
    cJSON_Delete(config);

    return irus_process_command(command);
}