
CC = gcc

# Sherpa-ONNX
SHERPA = $(CURDIR)/voice_model/sherpa-onnx-v1.13.5-linux-x64-shared

# Compiler flags
CFLAGS = -Wall -Wextra -Wpedantic -std=c17 -Isrc
CFLAGS += -I$(SHERPA)/include -D_DEFAULT_SOURCE

# Linker flags
LDFLAGS = -L$(SHERPA)/lib
LDFLAGS += -Wl,-rpath,$(SHERPA)/lib

LDLIBS = -lcjson -lsherpa-onnx-c-api -lonnxruntime -lasound

# Build
BUILD_DIR = build
ENGINE = $(BUILD_DIR)/irus

ENGINE_SOURCES = \
    src/main.c \
    src/core/engine/engine.c \
    src/core/engine/utils/resp_constructor.c \
    src/core/engine/voice/voice_manager.c \
    src/core/commands/command.c \
    src/core/init/config.c \
    src/core/init/validator.c \
    src/core/init/data_retrieval.c \
    src/core/IPC/connection_manager.c \
    src/core/IPC/response_handler.c \
    src/core/IPC/server/server_launcher.c \
    src/core/IPC/server/server_init.c \
    src/core/utils/formatter.c \
    src/core/utils/json_parser.c \
    src/core/utils/logger.c \
    src/exec/tool_manager.c \
    src/exec/tools/system.c \
    src/exec/tools/mcp.c \
    src/exec/tools/memory_loader.c \
    src/mcp/mcp_manager.c \
    src/mcp/result/tool_result.c \
    src/interface/cli.c \
    src/interface/slide.c

.PHONY: all run clean server

all: $(ENGINE)

$(BUILD_DIR):
	mkdir -p $(BUILD_DIR)

$(ENGINE): $(ENGINE_SOURCES) | $(BUILD_DIR)
	$(CC) $(CFLAGS) $(ENGINE_SOURCES) -o $@ $(LDFLAGS) $(LDLIBS)

run: $(ENGINE)
	./$(ENGINE) --start

server:
	python3 src/IPC/connection_pool.py

clean:
	rm -rf $(BUILD_DIR)
	find src -type d -name "__pycache__" -exec rm -rf {} +
