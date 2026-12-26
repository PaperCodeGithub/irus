
#include "response_handler.h"

#include <stdio.h>
#include <string.h>

#include <cjson/cJSON.h>

#include "exec/tool_manager.h"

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
        cJSON *name = cJSON_GetObjectItemCaseSensitive(event, "name");
        cJSON *arguments = cJSON_GetObjectItemCaseSensitive(event, "arguments");

        if (!cJSON_IsString(name) || !cJSON_IsObject(arguments))
        {
            fprintf(stderr, "\n[IRUS ERROR] Invalid tool call.\n");
            cJSON_Delete(event);
            return -1;
        }

        int message_length = snprintf(
            NULL, 0,
            "\n[IRUS] tool called: %s\n\n",
            name->valuestring
        );

        char message[message_length + 1];

        snprintf(
            message, sizeof(message),
            "[IRUS] tool called %s\n\n",
            name->valuestring
        );

        if (callback != NULL)
            callback(message, (size_t)message_length, context);

        char result[1024] = {0};

        int status = execute_tool(
            name->valuestring,
            arguments,
            result,
            sizeof(result)
        );

        cJSON *response = cJSON_CreateObject();

        if (response == NULL)
        {
            cJSON_Delete(event);
            return -1;
        }

        cJSON_AddStringToObject(response, "type", "tool_result");
        cJSON_AddStringToObject(response, "name", name->valuestring);

        if (status == 0)
        {
            cJSON_AddStringToObject(response, "result", result);
        }
        else
        {
            cJSON_AddStringToObject(response, "error", result[0] != '\0'
                ? result
                : "Tool execution failed");
        }
        char *json = cJSON_PrintUnformatted(response);

        if (json == NULL)
        {
            cJSON_Delete(response);
            cJSON_Delete(event);
            return -1;
        }

        int send_status = send_event(json);

        cJSON_free(json);
        cJSON_Delete(response);

        if (send_status < 0)
        {
            cJSON_Delete(event);
            return -1;
        }
    }
    else if (strcmp(type->valuestring, "error") == 0)
    {
        cJSON *message = cJSON_GetObjectItemCaseSensitive(event, "content");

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
