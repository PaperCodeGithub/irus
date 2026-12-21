
#include <stdio.h>
#include <string.h>

#include "core/engine/engine.h"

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

                if (strcmp(input, "exit") == 0)
                {
                    printf("IRUS shutting down.\n");
                    break;
                }
                else if (strcmp(input, "help") == 0)
                {
                    printf("Available commands:\n");
                    printf("  help       Show available commands\n");
                    printf("  exit       Exit IRUS\n");
                }
                else
                {
                    printf("Unknown command: %s\n", input);
                }
            }

            return 0;
        }

        default:
            printf("Usage:\n");
            printf("  irus --config\n");
            printf("  irus exit\n");
            return 1;
    }
}
