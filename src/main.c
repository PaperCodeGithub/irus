#include <stdio.h>
#include <stdlib.h>

#include "core/engine/engine.h"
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

    IRUSCommand command = irus_validate_command(argc, argv);

    int result = irus_process_command(command);

    cJSON_Delete(config);

    return result;
}