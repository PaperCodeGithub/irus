#ifndef IRUS_ENGINE_H
#define IRUS_ENGINE_H

#include "core/commands/command.h"
#include "core/IPC/connection_manager.h"

int irus_process_command(
    IRUSCommand command,
    const char *input_type
);

#endif