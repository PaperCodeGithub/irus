#include "memory_loader.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SKILL_PATH_FORMAT "data/procedural_memory/%s/SKILL.md"

static int validate_skill_name(const char *name)
{
    if (name == NULL || *name == '\0')
        return -1;

    for (const unsigned char *p = (const unsigned char *)name; *p; p++)
    {
        if (!isalnum(*p) && *p != '_' && *p != '-')
            return -1;
    }

    return 0;
}

tool_result memory_load_skill(const char *skill_name)
{
    if (validate_skill_name(skill_name) != 0)
        return tool_result_failure(
            TOOL_INVALID_ARGUMENTS,
            "Invalid skill name"
        );

    int path_length = snprintf(
        NULL, 0, SKILL_PATH_FORMAT, skill_name
    );

    if (path_length < 0)
        return tool_result_failure(
            TOOL_INTERNAL_ERROR,
            "Could not construct skill path"
        );

    char *path = malloc((size_t)path_length + 1);

    if (path == NULL)
        return tool_result_failure(
            TOOL_INTERNAL_ERROR,
            "Out of memory"
        );

    snprintf(path, (size_t)path_length + 1,
             SKILL_PATH_FORMAT, skill_name);

    FILE *file = fopen(path, "rb");
    free(path);

    if (file == NULL)
        return tool_result_failure(
            TOOL_FAILED,
            "Could not open skill '%s'",
            skill_name
        );

    if (fseek(file, 0, SEEK_END) != 0)
    {
        fclose(file);
        return tool_result_failure(
            TOOL_FAILED,
            "Could not read skill '%s'",
            skill_name
        );
    }

    long file_size = ftell(file);

    if (file_size < 0 || fseek(file, 0, SEEK_SET) != 0)
    {
        fclose(file);
        return tool_result_failure(
            TOOL_FAILED,
            "Could not determine skill file size"
        );
    }

    char *content = malloc((size_t)file_size + 1);

    if (content == NULL)
    {
        fclose(file);
        return tool_result_failure(
            TOOL_INTERNAL_ERROR,
            "Out of memory"
        );
    }

    size_t bytes_read = fread(content, 1, (size_t)file_size, file);

    if (bytes_read != (size_t)file_size || ferror(file))
    {
        free(content);
        fclose(file);

        return tool_result_failure(
            TOOL_FAILED,
            "Could not read skill '%s'",
            skill_name
        );
    }

    fclose(file);

    content[bytes_read] = '\0';

    tool_result result = tool_result_success(content);

    free(content);

    return result;
}
