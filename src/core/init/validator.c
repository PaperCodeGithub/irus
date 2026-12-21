#include <cjson/cJSON.h>
#include <stdbool.h>
#include <arpa/inet.h>

#include "core/init/validator.h"

bool irus_config_validate(cJSON *config)
{
    if (config == NULL || !cJSON_IsObject(config))
        return false;

    // Validate application information
    cJSON *name =
        cJSON_GetObjectItemCaseSensitive(config, "name");

    cJSON *version =
        cJSON_GetObjectItemCaseSensitive(config, "version");

    if (!cJSON_IsString(name) || name->valuestring == NULL)
        return false;

    if (!cJSON_IsString(version) || version->valuestring == NULL)
        return false;

    // Validate server configuration
    cJSON *server =
        cJSON_GetObjectItemCaseSensitive(config, "server");

    if (!cJSON_IsObject(server))
        return false;

    cJSON *address =
        cJSON_GetObjectItemCaseSensitive(server, "address");

    cJSON *port =
        cJSON_GetObjectItemCaseSensitive(server, "port");

    if (!cJSON_IsString(address) || address->valuestring == NULL)
        return false;

    if (!cJSON_IsNumber(port))
        return false;

    // Validate IPv4 address format
    struct in_addr ipv4;

    if (inet_pton(AF_INET, address->valuestring, &ipv4) != 1)
        return false;

    // Validate port range and integer value
    double port_value = port->valuedouble;

    if (port_value < 1 || port_value > 65535 ||
        port_value != (int)port_value)
        return false;

    return true;
}