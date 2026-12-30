#ifndef IRUS_TOOL_RESULT_H
#define IRUS_TOOL_RESULT_H

#include <stdbool.h>

#define TOOL_CONTENT_LIMIT (16 * 1024)

typedef enum
{
    TOOL_OK,
    TOOL_UNKNOWN,
    TOOL_INVALID_ARGUMENTS,
    TOOL_AMBIGUOUS,
    TOOL_SERVER_UNAVAILABLE,
    TOOL_TIMEOUT,
    TOOL_FAILED,
    TOOL_INTERNAL_ERROR
} tool_status;

typedef struct
{
    tool_status status;
    char *text;
    bool truncated;
} tool_result;

tool_result tool_result_success(const char *content);
tool_result tool_result_failure(tool_status status, const char *format, ...);
char *tool_result_to_json(const tool_result *result);
void tool_result_free(tool_result *result);

#endif