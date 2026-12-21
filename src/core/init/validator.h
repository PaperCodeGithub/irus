#ifndef IRUS_VALIDATOR_H
#define IRUS_VALIDATOR_H

#include <cjson/cJSON.h>
#include <stdbool.h>

bool irus_config_validate(cJSON *config);

#endif