#include <stdio.h>
#include <string.h>

#include "core/engine/engine.h"
#include "core/IPC/connection_manager.h"
#include "core/utils/formatter.h"


static void terminal_output(
    const char *output,
    size_t length,
    void *context
)
{
    (void)context;

    fwrite(output, 1, length, stdout);
    fflush(stdout);
}


static void format_stream(
    const char *chunk,
    size_t length,
    void *context
)
{
    IRUSFormatter *formatter = context;

    formatter_write(formatter, chunk, length);
}


int irus_process_command(IRUSCommand command)
{
    switch (command)
    {
        case IRUS_CMD_EXIT:
            printf("IRUS shutting down.\n");
            return 0;


        case IRUS_CMD_START:
        {
            char input[256];

            printf("[IRUS] Engine started.\n");

            while (1)
            {
                printf("\n>> ");
                fflush(stdout);

                if (fgets(input, sizeof(input), stdin) == NULL)
                    break;

                input[strcspn(input, "\n")] = '\0';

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

                int result = send_message(input, format_stream, formatter);

                if (result == 0)
                    result = formatter_finish(formatter);


                formatter_destroy(formatter);


                if (result != 0)
                {
                    printf("\n[IRUS] Communication or formatting error.\n");
                    break;
                }

                printf("\n");
            }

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