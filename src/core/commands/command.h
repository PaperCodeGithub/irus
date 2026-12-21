#ifndef IRUS_COMMAND_H
#define IRUS_COMMAND_H

typedef enum
{
    IRUS_CMD_INVALID,
    IRUS_CMD_EXIT,
    IRUS_CMD_CONFIG,
    IRUS_CMD_START
} IRUSCommand;

IRUSCommand irus_validate_command(int argc, char *argv[]);

#endif