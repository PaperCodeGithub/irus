
#ifndef IRUS_TOOL_MANAGER_H
#define IRUS_TOOL_MANAGER_H

#include <cjson/cJSON.h>

int execute_tool(
    const char *name,
    const cJSON *arguments,
    char **result
);

#endif
