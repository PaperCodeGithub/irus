#include "tool_result.h"

#include <cjson/cJSON.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *const status_names[] = {
    [TOOL_OK] = "ok",
    [TOOL_UNKNOWN] = "unknown_tool",
    [TOOL_INVALID_ARGUMENTS] = "invalid_arguments",
    [TOOL_AMBIGUOUS] = "ambiguous_tool",
    [TOOL_SERVER_UNAVAILABLE] = "server_unavailable",
    [TOOL_TIMEOUT] = "timeout",
    [TOOL_FAILED] = "tool_failed",
    [TOOL_INTERNAL_ERROR] = "internal_error"
};

static tool_result create_result(tool_status status, const char *text)
{
    tool_result result = { .status = status };
    size_t length = strlen(text);

    if (length > TOOL_CONTENT_LIMIT)
    {
        length = TOOL_CONTENT_LIMIT;

        while (length > 0 && ((unsigned char)text[length] & 0xC0) == 0x80)
            length--;

        result.truncated = true;
    }

    result.text = malloc(length + 1);

    if (result.text == NULL)
    {
        result.status = TOOL_INTERNAL_ERROR;
        return result;
    }

    memcpy(result.text, text, length);
    result.text[length] = '\0';

    return result;
}

tool_result tool_result_success(const char *content)
{
    return create_result(TOOL_OK, content != NULL ? content : "");
}

tool_result tool_result_failure(tool_status status, const char *format, ...)
{
    va_list arguments;
    va_list copy;

    va_start(arguments, format);
    va_copy(copy, arguments);

    int length = vsnprintf(NULL, 0, format, arguments);
    char *message = length >= 0 ? malloc((size_t)length + 1) : NULL;

    if (message != NULL)
        vsnprintf(message, (size_t)length + 1, format, copy);

    va_end(copy);
    va_end(arguments);

    if (message == NULL)
        return (tool_result){ .status = TOOL_INTERNAL_ERROR };

    tool_result result = create_result(status, message);

    free(message);

    return result;
}

char *tool_result_to_json(const tool_result *result)
{
    if (result == NULL)
        return NULL;

    cJSON *root = cJSON_CreateObject();

    if (root == NULL)
        return NULL;

    bool ok = result->status == TOOL_OK;
    const char *text = result->text != NULL ? result->text : "Out of memory";

    bool built = cJSON_AddBoolToObject(root, "ok", ok) &&
                 (ok || cJSON_AddStringToObject(root, "error", status_names[result->status])) &&
                 cJSON_AddStringToObject(root, ok ? "content" : "message", text) &&
                 cJSON_AddBoolToObject(root, "truncated", result->truncated);

    char *json = built ? cJSON_PrintUnformatted(root) : NULL;

    cJSON_Delete(root);

    return json;
}

void tool_result_free(tool_result *result)
{
    if (result == NULL)
        return;

    free(result->text);
    result->text = NULL;
}