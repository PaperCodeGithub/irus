#include "resp_constructor.h"

cJSON *construct_prompt_event(const char *content)
{
    if (content == NULL)
        return NULL;

    cJSON *event = cJSON_CreateObject();

    if (event == NULL)
        return NULL;

    cJSON_AddStringToObject(event, "type", "prompt");
    cJSON_AddStringToObject(event, "content", content);

    return event;
}
