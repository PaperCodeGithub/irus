#ifndef IRUS_SERVER_INIT_H
#define IRUS_SERVER_INIT_H

#include <cjson/cJSON.h>

int initialize_model_engine(
    const cJSON *config,
    const char *tools_config_path
);

#endif