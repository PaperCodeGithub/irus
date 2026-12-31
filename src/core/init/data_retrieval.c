#include "core/init/data_retrieval.h"

const char *irus_config_get_name(cJSON *config)
{
    cJSON *name = cJSON_GetObjectItemCaseSensitive(config, "name");

    if (!cJSON_IsString(name))
        return NULL;

    return name->valuestring;
}

const char *irus_config_get_version(cJSON *config)
{
    cJSON *version = cJSON_GetObjectItemCaseSensitive(config, "version");

    if (!cJSON_IsString(version))
        return NULL;

    return version->valuestring;
}

const char *irus_config_get_input(cJSON *config)
{
    cJSON *input = cJSON_GetObjectItemCaseSensitive(config, "input");

    if (!cJSON_IsString(input))
        return NULL;

    return input->valuestring;
}

const char *irus_config_get_server_address(cJSON *config)
{
    cJSON *server = cJSON_GetObjectItemCaseSensitive(config, "server");

    if (!cJSON_IsObject(server))
        return NULL;

    cJSON *address = cJSON_GetObjectItemCaseSensitive(server, "address");

    if (!cJSON_IsString(address))
        return NULL;

    return address->valuestring;
}

int irus_config_get_server_port(cJSON *config)
{
    cJSON *server = cJSON_GetObjectItemCaseSensitive(config, "server");

    if (!cJSON_IsObject(server))
        return 0;

    cJSON *port = cJSON_GetObjectItemCaseSensitive(server, "port");

    if (!cJSON_IsNumber(port))
        return 0;

    return port->valueint;
}