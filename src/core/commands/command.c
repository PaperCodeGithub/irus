#include <string.h>

#include "command.h"

IRUSCommand irus_validate_command(int argc, char *argv[])
{
    if (argc != 2)
        return IRUS_CMD_INVALID;

    if (strcmp(argv[1], "--config") == 0)
        return IRUS_CMD_CONFIG;

    if (strcmp(argv[1], "exit") == 0)
        return IRUS_CMD_EXIT;

    if (strcmp(argv[1], "--start") == 0)
        return IRUS_CMD_START;

    return IRUS_CMD_INVALID;
}