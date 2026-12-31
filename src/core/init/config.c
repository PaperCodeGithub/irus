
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
    cJSON *input = cJSON_GetObjectItemCaseSensitive(config, "input");

    if (!cJSON_IsString(name) || !cJSON_IsString(version)|| !cJSON_IsString(input))
    {
        printf("[ERROR] Invalid application configuration.\n");
        cJSON_Delete(config);
        return 1;
    }

    // Validate model configurations
    cJSON *models = cJSON_GetObjectItemCaseSensitive(config, "models");

    if (!cJSON_IsObject(models))
    {
        printf("[ERROR] Invalid models configuration.\n");
        cJSON_Delete(config);
        return 1;
    }

    cJSON *ollama = cJSON_GetObjectItemCaseSensitive(models, "ollama");
    cJSON *gemini = cJSON_GetObjectItemCaseSensitive(models, "gemini");

    if (!cJSON_IsObject(ollama) || !cJSON_IsObject(gemini))
    {
        printf("[ERROR] Missing model configuration.\n");
        cJSON_Delete(config);
        return 1;
    }

    // Validate Ollama configuration
    cJSON *ollama_provider = cJSON_GetObjectItemCaseSensitive(ollama, "provider");
    cJSON *ollama_name = cJSON_GetObjectItemCaseSensitive(ollama, "name");
    cJSON *ollama_active = cJSON_GetObjectItemCaseSensitive(ollama, "active");
    cJSON *ollama_api_key = cJSON_GetObjectItemCaseSensitive(ollama, "api_key");
    cJSON *think = cJSON_GetObjectItemCaseSensitive(ollama, "think");
    cJSON *keep_alive = cJSON_GetObjectItemCaseSensitive(ollama, "keep_alive");

    if (!cJSON_IsString(ollama_provider) ||
        !cJSON_IsString(ollama_name) ||
        !cJSON_IsBool(ollama_active) ||
        !cJSON_IsString(ollama_api_key) ||
        !cJSON_IsBool(think) ||
        !cJSON_IsNumber(keep_alive))
    {
        printf("[ERROR] Invalid Ollama configuration.\n");
        cJSON_Delete(config);
        return 1;
    }

    // Validate Gemini configuration
    cJSON *gemini_provider = cJSON_GetObjectItemCaseSensitive(gemini, "provider");
    cJSON *gemini_name = cJSON_GetObjectItemCaseSensitive(gemini, "name");
    cJSON *gemini_active = cJSON_GetObjectItemCaseSensitive(gemini, "active");
    cJSON *gemini_api_key = cJSON_GetObjectItemCaseSensitive(gemini, "api_key");

    if (!cJSON_IsString(gemini_provider) ||
        !cJSON_IsString(gemini_name) ||
        !cJSON_IsBool(gemini_active) ||
        !cJSON_IsString(gemini_api_key))
    {
        printf("[ERROR] Invalid Gemini configuration.\n");
        cJSON_Delete(config);
        return 1;
    }

    // Ensure exactly one model is active
    int active_count =
        cJSON_IsTrue(ollama_active) +
        cJSON_IsTrue(gemini_active);

    if (active_count != 1)
    {
        printf("[ERROR] Exactly one model must be active.\n");
        cJSON_Delete(config);
        return 1;
    }

    printf("%s v%s\n",
           irus_config_get_name(config),
           irus_config_get_version(config));

    printf("[SUCCESS] Configuration loaded.\n");

    *config_out = config;

    return 0;
}
