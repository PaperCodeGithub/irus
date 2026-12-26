#include "response_handler.h"

#include <stdio.h>
#include <string.h>

#include <cjson/cJSON.h>


int handle_response(
    const char *buffer,
    size_t length,
    IRUSStreamCallback callback,
    void *context
)
{
    cJSON *event = cJSON_ParseWithLength(buffer, length);

    if (event == NULL)
        return -1;

    cJSON *type = cJSON_GetObjectItemCaseSensitive(event, "type");

    if (!cJSON_IsString(type))
    {
        cJSON_Delete(event);
        return -1;
    }

    if (strcmp(type->valuestring, "text_delta") == 0)
    {
        cJSON *content = cJSON_GetObjectItemCaseSensitive(event, "content");

        if (cJSON_IsString(content) && callback != NULL)
        {
            callback(
                content->valuestring,
                strlen(content->valuestring),
                context
            );
        }
    }
    else if (strcmp(type->valuestring, "tool_call") == 0)
    {
        printf("\n[IRUS DEBUG] Tool call: ");

        char *json = cJSON_PrintUnformatted(event);

        if (json != NULL)
        {
            printf("%s\n", json);
            cJSON_free(json);
        }
    }
    else if (strcmp(type->valuestring, "error") == 0)
    {
        cJSON *message = cJSON_GetObjectItemCaseSensitive(event, "message");

        if (cJSON_IsString(message))
            fprintf(stderr, "\n[IRUS ERROR] %s\n", message->valuestring);
    }
    else if (strcmp(type->valuestring, "done") == 0)
    {
        cJSON_Delete(event);
        return 1;
    }

    cJSON_Delete(event);

    return 0;
}