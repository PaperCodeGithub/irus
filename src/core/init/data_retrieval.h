#ifndef IRUS_DATA_RETRIEVAL_H
#define IRUS_DATA_RETRIEVAL_H

#include <cjson/cJSON.h>

const char *irus_config_get_name(cJSON *config);
const char *irus_config_get_version(cJSON *config);

const char *irus_config_get_server_address(cJSON *config);
int irus_config_get_server_port(cJSON *config);
const char *irus_config_get_input(cJSON *config);

#endif