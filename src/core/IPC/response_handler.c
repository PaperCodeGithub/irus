
#include "response_handler.h"

#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#include <cjson/cJSON.h>

#include "exec/tool_manager.h"
#include "exec/tools/system.h"

static int request_command_approval(const char *command)
{
    char answer[16];

    fprintf(
        stderr,
        "\n[IRUS SECURITY]\n"
        "Command: %s\n"
        "Execute? (y/n): ",
        command
    );

    fflush(stderr);

    if (fgets(answer, sizeof(answer), stdin) == NULL)
        return 0;

    return answer[0] == 'y' || answer[0] == 'Y';
}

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
        cJSON *content = cJSON_GetObjectItemCaseSensitive(
            event, "content"
        );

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
        cJSON *name = cJSON_GetObjectItemCaseSensitive(
            event, "name"
        );

        cJSON *arguments = cJSON_GetObjectItemCaseSensitive(
            event, "arguments"
        );

        if (!cJSON_IsString(name) || !cJSON_IsObject(arguments))
        {
            fprintf(stderr, "\n[IRUS ERROR] Invalid tool call.\n");
            cJSON_Delete(event);
            return -1;
        }

        int message_length = snprintf(
            NULL,
            0,
            "\n[IRUS] executing %s\n\n",
            name->valuestring
        );

        char message[message_length + 1];

        snprintf(
            message,
            sizeof(message),
            "\n[IRUS] executing %s\n\n",
            name->valuestring
        );

        if (callback != NULL)
        {
            callback(
                message,
                (size_t)message_length,
                context
            );
        }

        /*
         * Runtime security approval.
         * The LLM cannot approve its own command.
         */
        if (strcmp(name->valuestring, "execute_shell_command") == 0)
        {
            cJSON *command = cJSON_GetObjectItemCaseSensitive(
                arguments,
                "command"
            );

            if (cJSON_IsString(command) &&
                shell_command_requires_approval(command->valuestring))
            {
                if (!request_command_approval(command->valuestring))
                {
                    const char *message = "Command cancelled by user.";
                    char *result = malloc(strlen(message) + 1);

                    if (result != NULL)
                        strcpy(result, message);

                    if (result == NULL)
                    {
                        cJSON_Delete(event);
                        return -1;
                    }

                    cJSON *response = cJSON_CreateObject();

                    if (response == NULL)
                    {
                        free(result);
                        cJSON_Delete(event);
                        return -1;
                    }

                    cJSON_AddStringToObject(
                        response, "type", "tool_result"
                    );

                    cJSON_AddStringToObject(
                        response, "name", name->valuestring
                    );

                    cJSON_AddStringToObject(
                        response, "result", result
                    );

                    free(result);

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
                    cJSON_Delete(event);

                    return send_status < 0 ? -1 : 0;
                }

                approve_next_shell_command();
            }
        }

        char *result = NULL;

        int status = execute_tool(
            name->valuestring,
            arguments,
            &result
        );

        /*fprintf(
            stderr,
            "[IRUS] %s returned: %.600s\n",
            name->valuestring,
            result != NULL ? result : "no result"
        );*/

        cJSON *response = cJSON_CreateObject();

        if (response == NULL)
        {
            free(result);
            cJSON_Delete(event);
            return -1;
        }

        if (strcmp(name->valuestring, "get_mcp_tools") == 0)
            cJSON_AddStringToObject(response, "type", "tool_result_set");
        else
            cJSON_AddStringToObject(response, "type", "tool_result");
        
        cJSON_AddStringToObject(response, "name", name->valuestring);

        if (status == 0 && result != NULL)
        {
            cJSON_AddStringToObject(response, "result", result);
        }
        else
        {
            cJSON_AddStringToObject(
                response,
                "error",
                result != NULL ? result : "Tool execution failed"
            );
        }

        free(result);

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
        cJSON *message = cJSON_GetObjectItemCaseSensitive(
            event, "content"
        );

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