# IRUS — Complete Project Context & Architecture Guide

You are working with **IRUS (Integrated Runtime for Universal Services)**, a project currently under active development.

This document provides the architectural context, existing implementation details, component responsibilities, communication workflows, design decisions, and future direction of the project.

Read this document carefully before proposing architectural changes or modifying source code.

Your responsibility is to understand the existing implementation, preserve the developer's architectural intentions, and help evolve IRUS incrementally.

---

# 1. Project Overview

## What is IRUS?

IRUS stands for **Integrated Runtime for Universal Services**.

It is a modular AI runtime designed to coordinate language models, memory systems, external tools, and other services through a unified native runtime.

The native runtime is written in C (C17), while the current AI backend is written in Python.

The fundamental design philosophy is to make C responsible for runtime-level orchestration and infrastructure, while allowing specialized services to provide capabilities such as LLM inference and persistent memory.

IRUS is not intended to be merely a terminal interface around Ollama.

Its long-term vision is to become a general-purpose AI runtime capable of:

- Running and coordinating AI agents.
- Connecting to multiple language models.
- Managing external tools through MCP.
- Providing persistent and contextual memory.
- Inspecting and interacting with local codebases.
- Managing filesystem, Git, terminal, and other services.
- Enforcing security and authorization centrally.
- Supporting different interfaces, including CLI and future graphical interfaces.
- Running continuously as a background runtime 24/7
- Actively sends proactive notifications depending on circumstance

## Core technologies

| Technology | Responsibility |
|---|---|
| C17 | Native runtime and core orchestration |
| Python | Current LLM and memory backend |
| TCP sockets | C-to-Python IPC |
| Ollama | Local LLM inference |
| SQLite | Conversation persistence |
| cJSON | C-side JSON parsing |
| GCC | C compilation |
| GNU Make | Build system |

Current development targets Linux and uses POSIX APIs.

---

# 2. Fundamental Architectural Philosophy

There are several important principles that should guide all architectural decisions.

### 2.1 C is the native runtime

The C runtime is intended to own the fundamental execution and orchestration responsibilities of IRUS.

It should not become dependent on Python to decide how the runtime operates.

### 2.2 Python is a service provider

The current Python backend provides:

- LLM inference.
- Model-specific integration.
- Conversation memory.
- Persistent conversation storage.
- Communication with Ollama.

The long-term architecture should make this backend replaceable without requiring a redesign of the native runtime.

### 2.3 MCP Engine is a core C component

The MCP Engine will be written in C.

It will act as the MCP client for all external MCP servers.

The LLM must never communicate directly with MCP servers. All tool discovery, authorization, validation, routing, and execution must pass through the MCP Engine.

### 2.4 Keep responsibilities separate

Examples:

- Formatter should not understand MCP.
- Memory Engine should not execute tools.
- MCP Engine should not generate conversational responses.
- LLM backend should not independently execute MCP tools.
- `engine.c` should coordinate orchestration without becoming a giant implementation containing every subsystem.

### 2.5 Prefer incremental development

IRUS is being developed incrementally.

Do not redesign or rewrite working components without a concrete architectural reason.

Understand the existing code before proposing modifications.

---

# 3. Current Project Structure

The uploaded project currently has the following structure:

```text
IRUS/
│
├── Makefile
├── CMakeLists.txt
├── README.md
│
├── build/
│   └── irus
│
├── config/
│   └── default.json
│
├── data/
│   └── conversations.db
│
├── logs/
│   ├── main.log
│   └── server.log
│
├── src/
│   │
│   ├── main.c
│   │
│   ├── core/
│   │   │
│   │   ├── commands/
│   │   │   ├── command.c
│   │   │   └── command.h
│   │   │
│   │   ├── engine/
│   │   │   ├── engine.c
│   │   │   └── engine.h
│   │   │
│   │   ├── init/
│   │   │   ├── config.c
│   │   │   ├── config.h
│   │   │   ├── data_retrieval.c
│   │   │   ├── data_retrieval.h
│   │   │   ├── validator.c
│   │   │   └── validator.h
│   │   │
│   │   ├── IPC/
│   │   │   ├── connection_manager.c
│   │   │   ├── connection_manager.h
│   │   │   │
│   │   │   └── server/
│   │   │       ├── server_launcher.c
│   │   │       └── server_launcher.h
│   │   │
│   │   └── utils/
│   │       ├── formatter.c
│   │       ├── formatter.h
│   │       ├── formatter_config.h
│   │       ├── json_parser.c
│   │       ├── json_parser.h
│   │       ├── logger.c
│   │       └── logger.h
│   │
│   ├── interface/
│   │   ├── cli.c
│   │   └── slide.c
│   │
│   ├── IPC/
│   │   ├── connection_pool.py
│   │   │
│   │   └── model/
│   │       └── llm_con.py
│   │
│   └── memory/
│       ├── __init__.py
│       ├── hot_memory.py
│       ├── memory_engine.py
│       ├── persistence_worker.py
│       │
│       └── utils/
│           └── conv_manager.py
│
└── tests/
    ├── test_hot_memory.py
    │
    └── unit/
        └── test_persistence.py
```

The `interface/cli.c` and `interface/slide.c` files are currently empty.

The `CMakeLists.txt` is also currently empty. The active build system is GNU Make.

The project contains no `requirements.txt` in the uploaded archive.

---

# 4. Current Process Architecture

IRUS currently runs as two processes:

1. Native C runtime.
2. Python backend process.

The C runtime launches the Python backend itself.

The Python backend starts its TCP server and waits for connections.

The C runtime then connects to that server.

## 4.1 Process startup

The entry point is:

`src/main.c`

Relevant code:

```c
#define IRUS_PYTHON_EXECUTABLE "python3"
#define IRUS_SERVER_SCRIPT "src/IPC/connection_pool.py"
#define IRUS_SERVER_TIMEOUT 10
```

The main function:

```c
int main(int argc, char *argv[])
{
    cJSON *config = NULL;

    IRUSServerProcess server = {
        .pid = -1,
        .running = 0
    };

    int exit_code = EXIT_FAILURE;

    if (init_config(&config) != 0)
    {
        fprintf(stderr,
                "[IRUS] Configuration initialization failed.\n");
        goto cleanup;
    }

    IRUSCommand command = irus_validate_command(argc, argv);

    if (command != IRUS_CMD_START)
    {
        exit_code = irus_process_command(command);
        goto cleanup;
    }

    const char *addr = irus_config_get_server_address(config);
    const int port = irus_config_get_server_port(config);

    if (irus_server_start(
            &server,
            IRUS_PYTHON_EXECUTABLE,
            IRUS_SERVER_SCRIPT
        ) != 0)
    {
        goto cleanup;
    }

    if (irus_server_wait(
            &server,
            addr,
            port,
            IRUS_SERVER_TIMEOUT
        ) != 0)
    {
        goto cleanup;
    }

    if (connect_to_server(addr, port) != 0)
    {
        goto cleanup;
    }

    exit_code = irus_process_command(command);

cleanup:

    close_connection();
    irus_server_stop(&server);

    if (config != NULL)
        cJSON_Delete(config);

    return exit_code;
}
```

The above represents the current startup flow, with error-reporting statements omitted for brevity.

### Startup sequence

```text
User launches IRUS
       |
       v
     main.c
       |
       v
 Load configuration
       |
       v
 Validate command
       |
       v
 Launch Python backend
       |
       v
 Wait for TCP server
       |
       v
 Connect C runtime to Python
       |
       v
 irus_process_command()
       |
       v
 Terminal interaction
```

## 4.2 Python process launcher

Location:

`src/core/IPC/server/server_launcher.c`

The C runtime uses:

- `fork()`
- `execlp()`
- `waitpid()`
- `kill()`
- `SIGTERM`

The Python backend is launched as a child process.

The `IRUSServerProcess` structure stores:

```c
typedef struct
{
    pid_t pid;
    int running;
} IRUSServerProcess;
```

`irus_server_start()` creates the child process.

`irus_server_wait()` repeatedly checks whether the configured TCP server is reachable.

`irus_server_stop()` terminates and waits for the child process.

This is the current Linux/POSIX implementation.

Note that the readiness check itself briefly opens a TCP connection before the actual C client connects.

---

# 5. Current IPC Architecture

The C runtime and Python backend communicate over TCP.

## Configuration

The current configuration is:

```json
{
    "server": {
        "address": "127.0.0.1",
        "port": 65432
    }
}
```

The Python backend listens on:

```python
HOST = "127.0.0.1"
PORT = 65432
```

The C runtime connects to the same endpoint.

## 5.1 Communication protocol

The current protocol uses a four-byte unsigned length prefix.

The length is transmitted in network byte order.

Conceptually:

```text
+----------------------+----------------------+
| 4-byte payload size  | Payload              |
+----------------------+----------------------+
```

C uses:

```c
uint32_t net_length = htonl((uint32_t)message_length);
```

Python uses:

```python
header = struct.pack("!I", len(payload))
```

Both sides read exact byte counts rather than assuming that one TCP `recv()` call returns an entire frame.

### C receive implementation

The C connection manager contains:

```c
static int recv_all(int sock, void *buffer, size_t length)
{
    size_t total = 0;
    char *ptr = buffer;

    while (total < length)
    {
        ssize_t received = recv(
            sock,
            ptr + total,
            length - total,
            0
        );

        if (received <= 0)
            return -1;

        total += (size_t)received;
    }

    return 0;
}
```

Python has an equivalent `recv_exact()` function.

## 5.2 Request workflow

The C client sends a prompt:

```c
send_all(client_sock, &net_length, sizeof(net_length));
send_all(client_sock, message, message_length);
```

The Python backend receives the four-byte header, reads the payload, and interprets it as UTF-8 text.

## 5.3 Streaming response workflow

The Python backend sends generated model output incrementally.

Its helper:

```python
def send_chunk(conn, data: str):
    payload = data.encode("utf-8")
    header = struct.pack("!I", len(payload))

    conn.sendall(header + payload)
```

Each generated token or text chunk is sent as an individual length-prefixed frame.

When the response finishes, Python sends an empty frame:

```python
send_chunk(conn, "")
```

This zero-length frame indicates the end of the current response.

The C client reads frames until it receives this zero-length terminator.

### Important protocol characteristics

- TCP is a byte stream, not a message protocol.
- Every frame has an explicit four-byte length.
- Response chunks are delivered through a callback.
- The zero-length response frame terminates the current response.
- The C connection manager currently has a maximum incoming frame size of 1 MiB.
- The current C connection manager uses one global socket variable.
- Communication is blocking and synchronous.

The existing protocol is a simple text-streaming protocol. It is not yet a typed agent-control protocol.

---

# 6. C Runtime Components

## 6.1 `main.c`

Location:

`src/main.c`

Responsibilities:

- Initialize configuration.
- Validate command-line arguments.
- Launch the Python backend.
- Wait for backend readiness.
- Establish the TCP connection.
- Invoke the runtime engine.
- Shut down the connection and child process.
- Release configuration resources.

It is the application's entry point and process lifecycle manager.

## 6.2 Command Manager

Location:

`src/core/commands/`

Files:

- `command.c`
- `command.h`

Current command enum:

```c
typedef enum
{
    IRUS_CMD_INVALID,
    IRUS_CMD_EXIT,
    IRUS_CMD_CONFIG,
    IRUS_CMD_START
} IRUSCommand;
```

The command validator currently recognizes:

```text
--config
exit
--start
```

The command manager is responsible for interpreting the initial CLI command.

## 6.3 Runtime Engine

Location:

`src/core/engine/`

Files:

- `engine.c`
- `engine.h`

This is the current terminal interaction coordinator.

It:

- Reads terminal input.
- Handles `/exit`.
- Creates an output formatter.
- Sends the user message through the connection manager.
- Receives response chunks through callbacks.
- Finishes and destroys the formatter.

Current terminal loop:

```c
case IRUS_CMD_START:
{
    char input[256];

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

        IRUSFormatter *formatter =
            formatter_create(terminal_output, NULL);

        if (formatter == NULL)
            break;

        int result = send_message(
            input,
            format_stream,
            formatter
        );

        if (result == 0)
            result = formatter_finish(formatter);

        formatter_destroy(formatter);

        if (result != 0)
        {
            printf("\n[IRUS] Communication or formatting error.\n");
            break;
        }
    }

    close_connection();

    return 0;
}
```

### Important current limitation

The current engine is not yet an agent orchestrator.

It performs a straightforward request-response cycle:

```text
Read user input
      |
      v
Send prompt
      |
      v
Receive text chunks
      |
      v
Format and display
      |
      v
Finish response
      |
      v
Read next prompt
```

The future architecture will extend this responsibility.

## 6.4 Connection Manager

Location:

`src/core/IPC/`

Files:

- `connection_manager.c`
- `connection_manager.h`

The public callback type:

```c
typedef void (*IRUSStreamCallback)(
    const char *chunk,
    size_t length,
    void *context
);
```

Public API:

```c
int connect_to_server(const char *address, int port);

int send_message(
    const char *message,
    IRUSStreamCallback callback,
    void *context
);

void close_connection(void);
```

Responsibilities:

- Maintain the C-side TCP connection.
- Send length-prefixed messages.
- Receive length-prefixed response frames.
- Deliver response chunks through a callback.
- Detect the zero-length end-of-response frame.

The callback receives a pointer and explicit length. Do not assume received buffers are null-terminated.

The connection manager should remain concerned with communication and framing, not terminal formatting or MCP execution.

## 6.5 Formatter

Location:

`src/core/utils/formatter.c`

Public interface:

```c
typedef struct IRUSFormatter IRUSFormatter;

typedef void (*IRUSFormatCallback)(
    const char *output,
    size_t length,
    void *context
);

IRUSFormatter *formatter_create(
    IRUSFormatCallback callback,
    void *context
);

int formatter_write(
    IRUSFormatter *formatter,
    const char *chunk,
    size_t length
);

int formatter_finish(IRUSFormatter *formatter);

void formatter_destroy(IRUSFormatter *formatter);
```

The formatter is a streaming terminal output processor.

It handles Markdown-like formatting, including:

- Bold and italic text.
- Underlining and strikethrough.
- Headings.
- Lists.
- Tables.
- Links.
- Code blocks.
- Syntax highlighting.
- Inline code.
- Mathematical expressions.
- ANSI styling.

The formatter receives raw model text and transforms it into terminal-friendly output.

### Current output callbacks

In `engine.c`:

```c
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
```

The stream callback:

```c
static void format_stream(
    const char *chunk,
    size_t length,
    void *context
)
{
    IRUSFormatter *formatter = context;

    formatter_write(formatter, chunk, length);
}
```

The actual terminal printing happens through `fwrite()` inside `terminal_output()`.

### Architectural rule

The formatter should only process user-facing text.

It should never receive MCP control messages, tool-call JSON, or internal runtime events.

## 6.6 Configuration Manager

Location:

`src/core/init/`

Files:

- `config.c`
- `config.h`
- `validator.c`
- `validator.h`
- `data_retrieval.c`
- `data_retrieval.h`

Responsibilities:

- Load `config/default.json`.
- Parse JSON using cJSON.
- Retrieve application metadata.
- Retrieve backend address and port.
- Validate configuration structures through the validator API.

Current configuration includes:

- Application name and version.
- Backend TCP address and port.
- Formatter options.

An important implementation detail: `init_config()` currently checks application name and version, but the full `irus_config_validate()` function is not called by `main.c` in the uploaded implementation.

Similarly, `formatter_config_load()` exists, but the current startup flow does not explicitly call it.

Do not assume all configuration values are currently being applied.

## 6.7 JSON Parser

Location:

`src/core/utils/json_parser.c`

Uses cJSON:

```c
cJSON *irus_json_parse(const char *data)
{
    if (data == NULL)
        return NULL;

    cJSON *json = cJSON_Parse(data);

    if (json == NULL)
        return NULL;

    return json;
}
```

It provides a small wrapper around cJSON parsing.

## 6.8 Logger

Location:

`src/core/utils/logger.c`

Public API:

```c
void irus_log(
    IRUSLogModule module,
    IRUSLogLevel level,
    const char *format,
    ...
);
```

Current log modules include:

- MAIN
- CONFIG
- VALIDATION
- ENGINE
- CLI
- SERVER
- RECOVERY
- IPC

Log levels:

- DEBUG
- INFO
- WARNING
- ERROR

### Logging design requirement

`main.log` is intended to be the master log.

Every event should be recorded in `main.log` as well as its corresponding subsystem log.

Subsystem logs should retain their detailed module-specific events.

The current implementation writes to `main.log` and the corresponding module-specific log for non-main modules.

---

# 7. Python Backend Components

The Python backend currently lives in:

```text
src/IPC/
```

It is responsible for accepting connections, managing conversation processing, and obtaining model output.

## 7.1 Connection Pool

Location:

`src/IPC/connection_pool.py`

Despite its filename, the current implementation handles clients synchronously rather than maintaining a concurrent worker pool.

Responsibilities:

- Create the TCP server.
- Listen on `127.0.0.1:65432`.
- Accept connections.
- Read length-prefixed prompts.
- Retrieve conversation history.
- Save user messages.
- Invoke the LLM integration.
- Stream model output to the C runtime.
- Save the completed assistant response.

Current core flow:

```python
def handle_client(conn, addr, memory):

    try:
        while True:

            header = recv_exact(conn, 4)

            if header is None:
                break

            length = struct.unpack("!I", header)[0]

            data = recv_exact(conn, length)

            if data is None:
                break

            if length == 0:
                continue

            prompt = data.decode("utf-8", errors="replace")

            history = memory.get_context()

            memory.save_conv("user", prompt)

            response = ""

            for token in llm_response(
                prompt,
                history=history
            ):
                response += token
                send_chunk(conn, token)

            memory.save_conv("assistant", response)

            send_chunk(conn, "")

    finally:
        conn.close()
```

This is a simplified representation of the existing code. Error handling is omitted.

### Important details

- One `MemoryEngine` instance is initialized for the backend process.
- The current server loop calls `handle_client()` directly.
- It does not start a new thread per accepted client.
- The server processes one connection at a time.
- The C runtime maintains a long-lived connection during its terminal session.
- The current user prompt is retrieved from the incoming request and supplied separately to the LLM.
- History is retrieved before the current prompt is added to HotMemory.

The Python backend also exposes a development-only memory-monitor server on port `65433`.

It is not part of the main production communication protocol.

## 7.2 LLM Integration

Location:

`src/IPC/model/llm_con.py`

Current model integration uses the Ollama Python package.

The current default model is:

```python
model: str = "qwen3.5:4b"
```

Current implementation:

```python
import ollama


def llm_response(
    text: str,
    history: list = None,
    model: str = "qwen3.5:4b"
):
    clean_text = text.strip()

    context = ""

    if history:
        for message in history:
            role = message["role"].upper()
            content = message["content"]

            context += f"{role}: {content}\n"

    context += f"USER: {clean_text}\nASSISTANT:"

    if not clean_text:
        return

    use_think = False

    if clean_text.startswith("/think"):
        use_think = True
        clean_text = clean_text.removeprefix("/think").strip()

    stream = ollama.generate(
        model=model,
        prompt=context,
        think=use_think,
        keep_alive=-1,
        stream=True
    )

    for chunk in stream:
        token = chunk["response"]

        if token:
            yield token
```

### Current behavior

- Receives user text.
- Converts conversation history into a textual prompt.
- Uses Ollama's `generate()` API.
- Streams response text.
- Supports a `/think` prefix.
- Keeps the model loaded with `keep_alive=-1`.

### Important distinction

The current implementation does not yet implement structured tool calling.

It currently uses textual prompt generation and returns text chunks.

Do not assume MCP integration or structured model events already exist.

---

# 8. Conversation Memory Architecture

Conversation memory is an important part of IRUS.

The Python memory system consists of four main components:

```text
src/memory/
│
├── hot_memory.py
├── memory_engine.py
├── persistence_worker.py
│
└── utils/
    └── conv_manager.py
```

The intended memory architecture is:

**HotMemory + SQLite = Full Conversation Context**

HotMemory is an unbounded in-memory buffer containing messages that have not yet been persisted.

SQLite stores older persisted messages.

A background worker continuously transfers messages from HotMemory to SQLite.

## 8.1 HotMemory

Location:

`src/memory/hot_memory.py`

Current implementation:

```python
from collections import deque
import threading


class HotMemory:

    def __init__(self, session_id):
        self.session_id = session_id
        self.messages = deque()
        self.condition = threading.Condition()

    def add_message(self, role, content):

        with self.condition:
            self.messages.append({
                "session_id": self.session_id,
                "role": role,
                "content": content
            })

            self.condition.notify()

    def get_history(self):

        with self.condition:
            return list(self.messages)
```

### Responsibilities

- Store messages that have not yet been persisted.
- Preserve their order.
- Provide thread-safe access.
- Notify the persistence worker when new messages arrive.

### Important architectural decisions

1. HotMemory has no maximum capacity.
2. It should not discard old messages merely to limit memory.
3. The persistence worker picks the oldest message.
4. A message must remain in HotMemory until its database transaction succeeds.
5. Only after successful persistence should the worker remove that message.

There is no separate write queue.

HotMemory itself is the persistence worker's work queue.

## 8.2 PersistenceWorker

Location:

`src/memory/persistence_worker.py`

Responsibilities:

- Run as a background thread.
- Wait for messages in HotMemory.
- Select the oldest message.
- Write it to SQLite.
- Remove it from HotMemory after successful persistence.
- Retain messages when a write fails.

Current central logic:

```python
with self.hot_memory.condition:

    while not self.hot_memory.messages and self.running:
        self.hot_memory.condition.wait()

    if not self.hot_memory.messages and not self.running:
        break

    message = self.hot_memory.messages[0]

    try:
        conv.store_message(
            self.table_name,
            message["session_id"],
            message["role"],
            message["content"]
        )

        self.hot_memory.messages.popleft()

    except sqlite3.Error as error:
        print(
            f"[IRUS] Persistence error: {error}",
            flush=True
        )
```

### Critical consistency requirement

The worker must hold the HotMemory condition lock while:

1. Selecting the oldest message.
2. Committing the database write.
3. Removing the message from HotMemory.

Context retrieval must also hold that same condition lock while reading persisted history and HotMemory.

This avoids a transfer race where a message could be temporarily absent from both sources or included twice.

### Full context consistency

At any instant, the intended architecture is:

```text
FULL CONTEXT
    |
    +---- SQLite persisted messages
    |
    +---- HotMemory unpersisted messages
```

A successful transfer moves a message from one source to the other.

It must never disappear from the logical conversation history during that transfer.

### Important implementation caveat

The current worker has retry and shutdown behavior that still deserves review.

In particular:

- Its initialization occurs before the main `try/finally`.
- It sleeps whenever messages remain, including after successful writes.
- A persistent database failure can prevent `stop()` from completing because the worker continues retrying pending messages.

These are implementation issues to review separately, not reasons to discard the memory architecture.

## 8.3 ConvManager

Location:

`src/memory/utils/conv_manager.py`

Responsibilities:

- Open SQLite connections.
- Create caller-specified tables.
- Insert conversation messages.
- Retrieve conversation history.
- Check whether a table exists.
- Close database connections.

The table name is supplied by the caller.

Example:

```python
conv.create_table("personal_conv")
```

Current schema:

```sql
CREATE TABLE IF NOT EXISTS personal_conv (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    session_id TEXT NOT NULL,
    role TEXT NOT NULL,
    content TEXT NOT NULL,
    timestamp DATETIME DEFAULT CURRENT_TIMESTAMP
);
```

The system supports multiple tables in the same database.

Different memory managers may use different tables and potentially different schemas in the future.

Do not replace this with an unnecessary generic schema abstraction.

## 8.4 MemoryEngine

Location:

`src/memory/memory_engine.py`

Responsibilities:

- Generate a unique session ID.
- Initialize HotMemory.
- Initialize the PersistenceWorker.
- Retrieve full conversation context.
- Save messages.
- Shut down persistence cleanly.

Current session initialization:

```python
self.session_id = str(uuid.uuid4())
```

Current initialization:

```python
def initialize_conv(self, database_name, table_name):

    self.hot_memory = HotMemory(self.session_id)

    self.database_path = f"{self.root_dir}/{database_name}"
    self.table_name = table_name

    self.persistence = PersistenceWorker(
        self.hot_memory,
        self.database_path,
        table_name
    )

    self.persistence.start()
```

Current context retrieval follows this pattern:

```python
with self.hot_memory.condition:

    if not conv.table_exists(self.table_name):
        db_history = []
    else:
        db_history = conv.get_history(
            self.table_name,
            self.session_id
        )

    hot_history = [
        {
            "role": message["role"],
            "content": message["content"]
        }
        for message in self.hot_memory.messages
        if message["session_id"] == self.session_id
    ]

    return db_history + hot_history
```

### Session lifecycle

A session ID identifies one conversation.

The current backend generates one session ID when its MemoryEngine is initialized.

The intended future behavior is to create a new session for a new client session or conversation lifecycle, rather than accidentally merging unrelated conversations.

### SQLite connection ownership

- The PersistenceWorker owns its SQLite connection.
- MemoryEngine/ConvManager uses a separate SQLite connection for history retrieval.
- Each connection should be used by its owning thread or execution context.
- SQLite write operations are committed before HotMemory removal.

---

# 9. Proposed Future Architecture: C-Controlled Agent Loop

This is the most important planned architectural change.

The current implementation is a simple C-to-Python request-response system.

The intended architecture will evolve into:

**C Runtime orchestrates the agent. Python provides model inference and memory services. MCP Engine executes tools.**

The architecture should retain:

- One C runtime process.
- One Python backend process.
- The existing C-to-Python TCP connection.
- MCP Engine as a component inside the C runtime.

Do not create an independent MCP server process unless a concrete future requirement justifies it.

## 9.1 Target architecture

```text
                  TERMINAL / FUTURE UI
                          |
                          |
                          v
                 +------------------+
                 |    C RUNTIME     |
                 |                  |
                 |   Agent Loop     |
                 |                  |
                 | Response Router  |
                 +--------+---------+
                          |
             +------------+------------+
             |                         |
             v                         v
     +---------------+         +---------------+
     | IRUSFormatter |         |  MCP Engine   |
     |               |         |               |
     | Text output   |         | Tool Discovery|
     |               |         | Tool Registry |
     +---------------+         | Authorization |
                               | Validation    |
                               | Execution     |
                               +-------+-------+
                                       |
                                       |
                                       v
                               +---------------+
                               |  MCP Servers  |
                               |               |
                               | Codebase      |
                               | Filesystem    |
                               | Git           |
                               | Terminal      |
                               | Other tools   |
                               +---------------+

                          |
                          |
                   Existing TCP IPC
                          |
                          |
                          v
                 +------------------+
                 |  PYTHON BACKEND  |
                 |                  |
                 |  LLM Adapter     |
                 |  Memory Engine   |
                 |                  |
                 +--------+---------+
                          |
                          v
                       Ollama
```

The diagram represents logical responsibilities, not a requirement that all modules communicate directly.

The agent loop belongs to the C runtime.

The Python backend should not know about MCP servers, server addresses, MCP authentication, or MCP execution.

## 9.2 Responsibilities in the target architecture

| Component | Language | Responsibility |
|---|---|---|
| Runtime | C | Application lifecycle |
| Agent Loop | C | Controls the model-tool-result cycle |
| Response Dispatcher | C | Routes typed backend events |
| MCP Engine | C | Manages MCP capabilities |
| Tool Registry | C | Stores discovered tool metadata |
| Tool Discovery | C | Finds relevant tools |
| Security Manager | C | Enforces permissions and policies |
| Execution Manager | C | Coordinates tool execution |
| MCP Client | C | Communicates with MCP servers |
| LLM Backend | Python | Model inference |
| Memory Engine | Python | Conversation history |
| Ollama | External process | Model inference |
| Formatter | C | Terminal presentation |
| MCP Servers | Independent processes/services | Execute individual tools |

These are proposed responsibilities. Their final module boundaries should be established before implementation.

---

# 10. MCP Engine: Intended Responsibilities

The MCP Engine will be a central C subsystem.

It will act as the MCP client for all MCP servers.

It must not be designed around a specific tool or MCP server.

For example, it should not contain special-purpose logic such as:

```text
if tool == "read_file":
    ...
else if tool == "search_code":
    ...
```

Instead, it should manage generic tool metadata, discovery, routing, validation, authorization, and execution.

## 10.1 MCP server management

The MCP Engine should manage connections to multiple independent MCP servers.

Potential servers:

- Codebase Intelligence Server.
- Filesystem Server.
- Git Server.
- Terminal Server.
- Database Server.
- Other third-party MCP servers.

Each server can expose multiple tools.

## 10.2 Tool discovery

MCP servers advertise their available tools through the MCP protocol.

The MCP Engine should discover and maintain a registry of these tools.

Example tool definition:

```json
{
    "name": "read_file",
    "description": "Read a source file from the workspace.",
    "inputSchema": {
        "type": "object",
        "properties": {
            "path": {
                "type": "string"
            }
        },
        "required": ["path"]
    }
}
```

The LLM does not need to know how the tool is implemented in C, Python, or another language.

It needs a meaningful tool name, description, and input schema.

## 10.3 Tool selection and context-window limits

The complete tool registry may contain hundreds or thousands of tools.

Do not send every discovered tool to the LLM on every request.

The MCP Engine should maintain the complete registry but expose only relevant tool definitions for the current task.

Potential approach:

1. Filter by metadata and categories.
2. Search descriptions and capabilities.
3. Use semantic retrieval when needed.
4. Apply authorization and availability filters.
5. Select definitions within a configurable token budget.
6. Supply those definitions to the LLM backend.

Tool discovery and tool execution are separate responsibilities.

The registry must remain complete even when only a small subset is exposed to the model.

## 10.4 Security

The model is not trusted to authorize its own actions.

The MCP Engine must independently validate:

- Server availability.
- Tool availability.
- Tool authorization.
- Argument schemas.
- Workspace boundaries.
- Filesystem permissions.
- Execution permissions.
- User approval requirements.
- Potentially destructive operations.

The LLM can request an action. It cannot grant itself permission to perform that action.

## 10.5 MCP execution

MCP Engine sends tool requests to the appropriate MCP server.

Example MCP request:

```json
{
    "jsonrpc": "2.0",
    "id": 10,
    "method": "tools/call",
    "params": {
        "name": "read_file",
        "arguments": {
            "path": "src/memory/memory_engine.py"
        }
    }
}
```

The MCP Engine receives the result and returns it to the C agent loop.

The Python backend does not communicate directly with the MCP server.

---

# 11. Target Agent Workflow

The C runtime should own the complete agent cycle.

Python should not decide when MCP tools execute.

## 11.1 Initial user request

Example:

```text
>> Find where authentication is implemented in this project.
```

Workflow:

```text
User Input
    |
    v
C Agent Loop
    |
    v
MCP Tool Discovery
    |
    v
Select relevant tools
    |
    v
Send user request + selected tool definitions
to Python LLM Backend
    |
    v
LLM generates response
```

## 11.2 Model returns ordinary text

If the model returns conversational text:

```text
The authentication logic appears to be in auth.c.
```

The Python backend reports the text to C.

C routes the text to IRUSFormatter.

The formatter displays it in the terminal.

## 11.3 Model requests a tool

If the model requests a tool:

```json
{
    "name": "search_code",
    "arguments": {
        "query": "authentication"
    }
}
```

Python reports the structured tool-call event to C.

C does not blindly execute it.

The C MCP Engine:

1. Checks the requested tool.
2. Checks authorization.
3. Validates arguments.
4. Executes the request through the appropriate MCP server.
5. Returns the result.

## 11.4 Continue model generation

The C agent loop sends the tool result back to the Python backend.

Python uses the result as additional model context.

The model may:

- Request another tool.
- Request more information.
- Return an ordinary response.

This process continues until the model finishes its turn or an execution limit is reached.

### Target workflow

```text
              USER REQUEST
                   |
                   v
              C AGENT LOOP
                   |
                   v
             TOOL DISCOVERY
                   |
                   v
           SELECTED TOOL SCHEMAS
                   |
                   v
             PYTHON BACKEND
                   |
                   v
                  LLM
                   |
             MODEL RESPONSE
                   |
             +-----+------+
             |            |
             v            v
          TEXT         TOOL CALL
             |            |
             v            v
        FORMATTER      MCP ENGINE
             |            |
             v            v
          TERMINAL     VALIDATION
                          |
                          v
                       EXECUTION
                          |
                          v
                       MCP SERVER
                          |
                          v
                       TOOL RESULT
                          |
                          v
                     C AGENT LOOP
                          |
                          v
                   PYTHON BACKEND
                          |
                          v
                         LLM
```

This is a repeated model-tool-result cycle controlled by C.

---

# 12. Proposed IPC Evolution

The current IPC protocol is text-only.

The target architecture needs typed communication.

However, the goal is to retain the existing TCP connection rather than introducing a separate connection solely for MCP.

The C runtime should distinguish:

- Ordinary text.
- Tool-call requests.
- Turn completion.
- Errors.
- Other necessary control events.

An illustrative event structure:

```json
{
    "type": "text_delta",
    "turn_id": "turn-001",
    "content": "I will inspect the source files."
}
```

Tool-call event:

```json
{
    "type": "tool_call",
    "turn_id": "turn-001",
    "name": "search_code",
    "arguments": {
        "query": "authentication"
    }
}
```

Completion event:

```json
{
    "type": "done",
    "turn_id": "turn-001"
}
```

Error event:

```json
{
    "type": "error",
    "turn_id": "turn-001",
    "message": "Model generation failed."
}
```

These are conceptual examples, not an established final protocol.

### Important protocol design considerations

The final protocol should define:

- Message types.
- Request IDs.
- Turn IDs.
- Message framing.
- Streaming behavior.
- Tool-call serialization.
- Tool-result delivery.
- Error propagation.
- Cancellation.
- Timeouts.
- Maximum message sizes.
- Shutdown behavior.

Do not assume one TCP `recv()` or callback invocation equals one complete JSON message.

The current C API is synchronous: `send_message()` sends a request and reads response frames until the zero-length terminator.

The future protocol must account for this when designing the agent loop.

One viable direction is an alternating request/response cycle over the same persistent connection:

```text
C sends model request
       |
       v
Python streams model events
       |
       v
Python signals end of model round
       |
       v
C handles text or executes tools
       |
       v
C sends continuation/tool results
       |
       v
Python continues model generation
```

The exact framing and message envelopes still need architectural design.

### Responsibility boundary

Python should only report model events.

C should decide what to do with them.

Python must not:

- Connect directly to MCP servers.
- Execute MCP tools.
- Select arbitrary MCP server addresses.
- Bypass C-side security validation.

---

# 13. Important Design Decisions Already Established

Preserve these decisions unless there is a strong technical reason to revisit them.

| Decision | Intended design |
|---|---|
| Native runtime | C17 |
| Current backend | Python |
| MCP Engine | Core C subsystem |
| MCP client ownership | MCP Engine |
| Agent loop | C runtime |
| LLM inference | Python backend |
| Conversation memory | Python backend |
| IPC | One existing TCP connection initially |
| MCP server process | Independent of IRUS runtime |
| Tool authorization | C MCP Engine |
| Tool registry | Complete registry maintained by MCP Engine |
| LLM tool definitions | Only relevant authorized subset |
| Formatter | Text-only output processing |
| Memory buffering | Unbounded HotMemory |
| Persistence | Background worker |
| Database | SQLite |
| Memory consistency | SQLite + HotMemory |

---

# 14. Current Build and Execution

## Build

The active Makefile uses:

```makefile
CC = gcc

CFLAGS = -Wall -Wextra -Wpedantic -std=c17 -Isrc
LDFLAGS = -lcjson
```

Build command:

```bash
make
```

Clean build:

```bash
make clean
make
```

The output binary is:

```text
build/irus
```

## Start backend manually

```bash
python3 src/IPC/connection_pool.py
```

Normally, this is launched automatically by the C runtime.

## Run IRUS

```bash
./build/irus --start
```

## Ollama

The current backend expects Ollama to be available locally.

The model name is currently specified in:

```text
src/IPC/model/llm_con.py
```

Default model:

```text
qwen3.5:4b
```

The current LLM integration uses the Ollama Python package.

No Python dependency manifest is present in the uploaded project.

---

# 15. Current Runtime Services

| Service | Address | Purpose |
|---|---|---|
| Python backend | `127.0.0.1:65432` | Main C/Python IPC |
| Memory monitor | `127.0.0.1:65433` | Development inspection |
| Ollama | `127.0.0.1:11434` | Local model inference |

The memory monitor is a separate development utility, not the primary memory communication channel.

---

# 16. Known Implementation Limitations

These are observations about the uploaded code, not necessarily architectural defects.

Do not silently assume they have already been fixed.

### C runtime

- Terminal input currently uses a fixed 256-byte buffer.
- The terminal interaction loop is synchronous.
- The connection manager uses a single global socket.
- Incoming response frames are limited to 1 MiB.
- `send_message()` reads until a zero-length response frame.
- `format_stream()` does not currently propagate the return value of `formatter_write()`.
- The current engine has no typed response dispatcher.
- The current engine has no agent loop.

### Python backend

- `connection_pool.py` processes accepted clients sequentially.
- It does not currently implement a concurrent connection pool.
- The LLM backend returns plain text chunks.
- There is no structured tool-call handling.
- There is no MCP integration.
- The memory monitor is intended for development testing.
- If MemoryEngine initialization fails, the current `main()` exception handler logs the failure but does not immediately return before using `memory`. This needs correction.

### Memory

- HotMemory is unbounded.
- PersistenceWorker uses the HotMemory condition lock for the write-and-remove transfer.
- SQLite history retrieval uses the same lock when combining database and HotMemory context.
- PersistenceWorker retry and shutdown behavior requires further review.
- The current MemoryEngine uses one session ID per backend MemoryEngine instance.

### Configuration and build

- The full configuration validator is not currently invoked by the main startup flow.
- Formatter configuration loading is not explicitly performed by the current startup flow.
- `CMakeLists.txt` is empty.
- `interface/cli.c` and `interface/slide.c` are empty.
- No `requirements.txt` is included.

### Tests

The repository includes HotMemory and persistence tests.

However, `tests/unit/test_persistence.py` references an older PersistenceWorker/MemoryEngine API, including `write_queue` and methods that do not match the current implementation.

Do not assume that the current tests all pass.

---

# 17. Development Methodology

This is particularly important.

The developer prefers incremental, architecture-first development.

When working on IRUS:

1. Understand the existing implementation before proposing changes.
2. Explain the responsibility of a component before implementing it.
3. Work in small steps.
4. Do not introduce unnecessary abstractions.
5. Do not rewrite existing working code without justification.
6. Do not assume a proposed code change has been applied.
7. Do not skip ahead to later implementation stages.
8. Respect the established architecture and terminology.
9. When modifying code, inspect the actual current file first.
10. Keep the C/Python separation intentional.

The developer often works interactively, using the word **"next"** to indicate that the current step is complete and the next small step should be discussed.

When asked to implement something incrementally, provide only the immediate next step rather than an entire implementation roadmap in code.

When the developer shares code, analyze that exact code rather than assuming it matches an earlier version.

If you disagree with an established architectural decision, explain the concrete technical reason instead of silently changing the design.

---

# 18. How You Should Approach Future Work

Before making architectural or implementation recommendations:

- Determine whether the request concerns the existing architecture or the proposed target architecture.
- Identify which components are affected.
- Explain how the change interacts with existing IPC and memory behavior.
- Preserve established responsibilities.
- Distinguish current implementation from future design.
- Avoid inventing implemented functionality.

For substantial changes, first explain the design and get agreement before writing large amounts of code.

When implementing, keep changes focused and compatible with the current project.

---

# 19. Immediate Architectural Direction

The next major architectural evolution is the introduction of the MCP Engine and the C-controlled agent loop.

The preferred direction is:

**One C runtime process + one Python backend process + one existing C/Python TCP connection + an in-process C MCP Engine.**

C owns orchestration.

Python provides model inference and memory.

MCP Engine owns all MCP communication and tool execution.

The formatter handles only user-facing text.

Individual MCP servers provide capabilities independently.

The architecture should allow IRUS to grow without making the LLM backend responsible for runtime control.

---

# 20. Instructions for This Conversation

You now have the project context needed to work on IRUS.

Do not immediately start rewriting the project or implementing the MCP Engine.

First, demonstrate that you understand the architecture by summarizing:

1. The current two-process architecture.
2. The existing request/response communication workflow.
3. The HotMemory and PersistenceWorker design.
4. The responsibilities of the major C and Python components.
5. The proposed C-controlled agent architecture.
6. The difference between what currently exists and what is planned.

Then wait for the developer's next instruction.

**Treat the actual project source code as the authority for implementation details. This document provides architectural context, but if a later source-code inspection reveals a difference, explicitly identify it rather than assuming.**

IRUS is intended to become a modular, extensible AI runtime. Every architectural decision should contribute to that goal without introducing complexity that the project does not yet need.
