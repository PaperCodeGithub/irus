
#include <cjson/cJSON.h>
#include <stdio.h>
#include <stdlib.h>

#include "core/init/config.h"
#include "core/init/validator.h"
#include "core/init/data_retrieval.h"
#include "core/utils/json_parser.h"

int init_config(cJSON **config_out)
{
    if (config_out == NULL)
        return 1;

    *config_out = NULL;

    FILE *file = fopen("config/default.json", "r");

    if (file == NULL)
    {
        printf("[ERROR] Cannot open configuration file.\n");
        return 1;
    }

    char buffer[4096];

    size_t size = fread(buffer, 1, sizeof(buffer) - 1, file);
    buffer[size] = '\0';

    fclose(file);

    cJSON *config = irus_json_parse(buffer);

    if (config == NULL)
    {
        printf("[ERROR] Failed to parse configuration.\n");
        return 1;
    }

    // Validate application information
    cJSON *name = cJSON_GetObjectItemCaseSensitive(config, "name");
    cJSON *version = cJSON_GetObjectItemCaseSensitive(config, "version");

    if (!cJSON_IsString(name) || !cJSON_IsString(version))
    {
        printf("[ERROR] Invalid application configuration.\n");
        cJSON_Delete(config);
        return 1;
    }

    printf("%s v%s\n",
           irus_config_get_name(config),
           irus_config_get_version(config));

    printf("[SUCCESS] Configuration loaded.\n");

    // Transfer ownership to caller
    *config_out = config;

    return 0;
}
