#include <cjson/cJSON.h>
#include <stdio.h>
#include "core/utils/json_parser.h"

cJSON *irus_json_parse(const char *data)
{
    if (data == NULL)
    {
        return NULL;
    }

    cJSON *json = cJSON_Parse(data);

    if (json == NULL)
    {
        const char *error = cJSON_GetErrorPtr();

        if (error != NULL)
        {
            fprintf(stderr, "JSON parse error: %s\n", error);
        }

        return NULL;
    }

    return json;
}