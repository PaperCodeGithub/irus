
CC = gcc

CFLAGS = -Wall -Wextra -Wpedantic -std=c17 -Isrc
LDFLAGS = -lcjson

BUILD_DIR = build
ENGINE = $(BUILD_DIR)/irus

ENGINE_SOURCES = \
    src/main.c \
    src/core/engine/engine.c \
    src/core/commands/command.c \
    src/core/init/config.c \
    src/core/init/validator.c \
    src/core/init/data_retrieval.c \
    src/core/utils/json_parser.c \
    src/core/utils/logger.c \
    src/interface/cli.c \
    src/interface/slide.c

all: $(ENGINE)

$(BUILD_DIR):
	mkdir -p $(BUILD_DIR)

$(ENGINE): $(ENGINE_SOURCES) | $(BUILD_DIR)
	$(CC) $(CFLAGS) $(ENGINE_SOURCES) -o $(ENGINE) $(LDFLAGS)

run: $(ENGINE)
	./$(ENGINE) --start

clean:
	rm -rf $(BUILD_DIR)

.PHONY: all run clean
