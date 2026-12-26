
#include "server_init.h"

#include <stdio.h>
#include <stdlib.h>

#include "core/utils/json_parser.h"
#include "core/IPC/connection_manager.h"


static cJSON *load_tools_config(const char *path)
{
    if (path == NULL)
        return NULL;

    FILE *file = fopen(path, "r");

    if (file == NULL)
    {
        fprintf(stderr, "[IRUS] Cannot open tools configuration.\n");
        return NULL;
    }

    if (fseek(file, 0, SEEK_END) != 0)
    {
        fclose(file);
        return NULL;
    }

    long file_size = ftell(file);

    if (file_size < 0)
    {
        fclose(file);
        return NULL;
    }

    rewind(file);

    char *buffer = malloc((size_t)file_size + 1);

    if (buffer == NULL)
    {
        fclose(file);
        return NULL;
    }

    size_t bytes_read = fread(buffer, 1, (size_t)file_size, file);

    fclose(file);

    if (bytes_read != (size_t)file_size)
    {
        free(buffer);
        return NULL;
    }

    buffer[bytes_read] = '\0';

    cJSON *tools = irus_json_parse(buffer);

    free(buffer);

    if (!cJSON_IsArray(tools))
    {
        fprintf(stderr, "[IRUS] Invalid tools configuration.\n");
        cJSON_Delete(tools);
        return NULL;
    }

    return tools;
}

int initialize_model_engine(
    const cJSON *config,
    const char *tools_config_path
)
{
    if (config == NULL || tools_config_path == NULL)
        return -1;

    const cJSON *model = cJSON_GetObjectItemCaseSensitive(
        config, "model"
    );

    if (!cJSON_IsObject(model))
        return -1;

    cJSON *tools = load_tools_config(tools_config_path);

    if (tools == NULL)
        return -1;

    cJSON *event = cJSON_CreateObject();

    if (event == NULL)
    {
        cJSON_Delete(tools);
        return -1;
    }

    cJSON_AddStringToObject(event, "type", "initialize");

    cJSON_AddItemToObject(
        event,
        "model",
        cJSON_Duplicate(model, 1)
    );

    cJSON_AddItemToObject(event, "tools", tools);

    char *json = cJSON_PrintUnformatted(event);

    if (json == NULL)
    {
        cJSON_Delete(event);
        return -1;
    }

    int status = send_event(json);

    free(json);
    cJSON_Delete(event);

    return status;
}