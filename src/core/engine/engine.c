#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <cjson/cJSON.h>

#include "core/engine/engine.h"
#include "core/IPC/connection_manager.h"
#include "core/utils/formatter.h"
#include "core/engine/utils/resp_constructor.h"
#include "core/engine/voice/voice_manager.h"

#define VOICE_KBD   "/dev/input/by-path/pci-0000:00:14.0-usb-0:2:1.0-event-kbd"
#define VOICE_MODEL "voice_model/" \
                    "sherpa-onnx-nemotron-speech-streaming-en-0.6b-560ms-int8-2026-04-25"
#define VOICE_GAIN  4.0f


static void terminal_output(const char *output, size_t length, void *context)
{
    (void)context;

    fwrite(output, 1, length, stdout);
    fflush(stdout);
}


static void format_stream(const char *chunk, size_t length, void *context)
{
    IRUSFormatter *formatter = context;

    formatter_write(formatter, chunk, length);
}


/* Matches a spoken "exit", "Exit." and so on. */
static int is_spoken_exit(const char *s)
{
    while (isspace((unsigned char)*s))
        s++;
    if (strncasecmp(s, "exit", 4) != 0)
        return 0;
    for (s += 4; *s; s++)
        if (!isspace((unsigned char)*s) && !ispunct((unsigned char)*s))
            return 0;
    return 1;
}


/* Fills input with one turn. Returns -1 when there is no more input. */
static int read_input(int voice, char *input, size_t size)
{
    if (!voice)
    {
        printf("\n>> ");
        fflush(stdout);

        if (fgets(input, size, stdin) == NULL)
            return -1;

        input[strcspn(input, "\n")] = '\0';
        return 0;
    }

    printf("\n[Hold Right Ctrl to speak]\n");
    fflush(stdout);

    char *spoken = voice_listen();
    if (spoken == NULL)
        return -1;

    snprintf(input, size, "%s", spoken);
    free(spoken);

    if (is_spoken_exit(input))
        snprintf(input, size, "/exit");

    return 0;
}


int irus_process_command(IRUSCommand command, const char *input_type)
{
    switch (command)
    {
        case IRUS_CMD_EXIT:
            printf("IRUS shutting down.\n");
            return 0;


        case IRUS_CMD_START:
        {
            int voice = strcmp(input_type, "text") != 0;

            if (voice && voice_init(VOICE_KBD, VOICE_MODEL, VOICE_GAIN) != 0)
            {
                printf("[IRUS] Voice initialization failed.\n");
                return 1;
            }

            printf(voice ? "[IRUS] Input type is set to voice" : "[IRUS] Input type is set to text");

            char input[4096];
            while (read_input(voice, input, sizeof(input)) == 0)
            {
                if (strcmp(input, "/exit") == 0)
                {
                    printf("IRUS shutting down.\n");
                    break;
                }

                if (input[0] == '\0')
                    continue;

                IRUSFormatter *formatter = formatter_create(terminal_output, NULL);

                if (formatter == NULL)
                {
                    printf("[IRUS] Formatter initialization failed.\n");
                    break;
                }

                printf("\n");

                cJSON *event = construct_prompt_event(input);

                if (event == NULL)
                {
                    printf("[IRUS] Event construction failed.\n");
                    formatter_destroy(formatter);
                    break;
                }

                char *message = cJSON_PrintUnformatted(event);

                if (message == NULL)
                {
                    printf("[IRUS] Event serialization failed.\n");
                    cJSON_Delete(event);
                    formatter_destroy(formatter);
                    break;
                }

                int result = send_message(message, format_stream, formatter);

                cJSON_free(message);
                cJSON_Delete(event);

                if (result == 0)
                    result = formatter_finish(formatter);

                formatter_destroy(formatter);

                if (result != 0)
                {
                    printf("\n[IRUS] Communication or formatting error.\n");
                    break;
                }
            }

            if (voice)
                voice_close();

            close_connection();

            return 0;
        }


        default:
            printf("Usage:\n");
            printf("  irus --config\n");
            printf("  irus exit\n");

            return 1;
    }
}