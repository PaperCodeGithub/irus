# IRUS — Architecture & System Design

**IRUS (Integrated Runtime for Universal Services)**

IRUS is a modular AI runtime built around a native C runtime and a service-oriented backend architecture. It is designed to coordinate language models, memory systems, external tools, and other services through a unified runtime.

This document describes the system architecture, process lifecycle, component responsibilities, communication protocols, memory design, and planned architectural direction of IRUS.

It distinguishes between the **current implementation** and the **planned architecture** so that developers can understand what exists today and what is intended to be developed.

---

# 1. Architectural Overview

## 1.1 Design Philosophy

IRUS is designed around a native runtime that coordinates independent capabilities.

The fundamental architectural principle is:

**The runtime controls execution; specialized services provide capabilities.**

The native runtime is written in C (C17), while the current backend uses Python for language model integration and conversation memory.

The architecture separates responsibilities into distinct components:

- **C Runtime:** Application lifecycle and execution orchestration.
- **LLM Backend:** Language model inference.
- **Memory Engine:** Conversation context and persistence.
- **MCP Engine (planned):** Tool discovery, authorization, and execution.
- **MCP Servers (planned):** Independent providers of external capabilities.
- **Formatter:** Converts model-generated text into terminal-friendly output.

The long-term goal is to make the runtime independent of any particular language model, inference provider, or external tool implementation.

## 1.2 Technology Stack

| Technology | Purpose |
|---|---|
| C17 | Native runtime |
| Python | Current backend services |
| TCP sockets | Inter-process communication |
| Ollama | Local LLM inference |
| SQLite | Persistent conversation storage |
| cJSON | C-side JSON processing |
| GCC | C compilation |
| GNU Make | Build system |
| POSIX APIs | Process and socket management |

---

# 2. Process Architecture

## 2.1 Current Architecture

IRUS currently runs as two processes.

1. **C Runtime:** The main application process.
2. **Python Backend:** Handles LLM integration and conversation memory.

The C runtime launches the Python backend as a child process and establishes a TCP connection with it.

```text
+--------------------------------------+
|             IRUS Runtime             |
|                                      |
|  main.c                              |
|    |                                 |
|    +-- Configuration                 |
|    +-- Process Manager               |
|    +-- Runtime Engine                |
|    +-- Connection Manager            |
|    +-- Formatter                    |
|                                      |
+------------------+-------------------+
                   |
                   | TCP / IPC
                   |
+------------------+-------------------+
|            Python Backend            |
|                                      |
|  Connection Pool                     |
|    |                                 |
|    +-- Memory Engine                 |
|    |      |                          |
|    |      +-- HotMemory              |
|    |      +-- PersistenceWorker      |
|    |      +-- ConvManager            |
|    |                                 |
|    +-- LLM Integration               |
|             |                        |
+-------------+------------------------+
              |
              v
           Ollama
```

The C runtime owns the application's lifecycle. Python provides the current inference and memory services.

## 2.2 Startup Lifecycle

The entry point is:

`src/main.c`

The runtime follows this sequence:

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
 Wait for backend readiness
        |
        v
 Establish TCP connection
        |
        v
 Start runtime interaction
        |
        v
 Handle user requests
        |
        v
 Shutdown
        |
        +---- Close TCP connection
        |
        +---- Stop Python process
        |
        +---- Release configuration
```

### Process initialization

The C runtime uses POSIX process management:

- `fork()` creates the child process.
- `execlp()` launches the Python backend.
- `waitpid()` monitors and reaps the child process.
- `kill()` sends a termination signal.
- `SIGTERM` is used during normal shutdown.

The implementation is located in:

`src/core/IPC/server/server_launcher.c`

The process information is maintained through:

```c
typedef struct
{
    pid_t pid;
    int running;
} IRUSServerProcess;
```

The launcher exposes three primary operations:

```c
int irus_server_start(
    IRUSServerProcess *server,
    const char *python_path,
    const char *server_script
);

int irus_server_wait(
    IRUSServerProcess *server,
    const char *address,
    int port,
    int timeout_seconds
);

void irus_server_stop(IRUSServerProcess *server);
```

The readiness check currently attempts a TCP connection to determine whether the Python backend is listening.

---

# 3. Inter-Process Communication (IPC)

## 3.1 Connection Architecture

The C runtime and Python backend communicate through a TCP connection.

Current endpoint:

| Property | Value |
|---|---|
| Host | `127.0.0.1` |
| Port | `65432` |
| Protocol | TCP |
| Direction | Bidirectional |
| Current connection model | Persistent connection |

The address and port are configurable through:

`config/default.json`

```json
{
    "server": {
        "address": "127.0.0.1",
        "port": 65432
    }
}
```

## 3.2 Message Framing

TCP does not preserve application message boundaries. Therefore, IRUS uses explicit length-prefixed framing.

Every message consists of:

```text
+-------------------------+----------------------+
| 4-byte payload length   | Payload              |
+-------------------------+----------------------+
```

The length is an unsigned 32-bit integer transmitted in network byte order.

### C implementation

```c
uint32_t net_length = htonl((uint32_t)message_length);

send_all(
    client_sock,
    &net_length,
    sizeof(net_length)
);

send_all(
    client_sock,
    message,
    message_length
);
```

### Python implementation

```python
def send_chunk(conn, data: str):
    payload = data.encode("utf-8")
    header = struct.pack("!I", len(payload))

    conn.sendall(header + payload)
```

Both implementations use exact-length read/write loops to handle partial TCP operations.

## 3.3 Streaming Responses

The current IPC protocol supports streaming model output.

Python sends individual response chunks as length-prefixed frames.

The C runtime receives each frame and forwards its payload through a callback.

A zero-length frame indicates the end of the current response.

```text
Python Backend
      |
      | Response chunk 1
      v
   TCP Frame
      |
      v
   C Runtime
      |
      v
   Callback
      |
      v
   Formatter

      ...

Python Backend
      |
      | Zero-length frame
      v
 End of response
```

### C callback interface

Defined in:

`src/core/IPC/connection_manager.h`

```c
typedef void (*IRUSStreamCallback)(
    const char *chunk,
    size_t length,
    void *context
);
```

The current connection manager exposes:

```c
int connect_to_server(
    const char *address,
    int port
);

int send_message(
    const char *message,
    IRUSStreamCallback callback,
    void *context
);

void close_connection(void);
```

The current implementation has a maximum incoming frame size of 1 MiB.

### Current protocol limitations

The existing protocol is designed for text-based request/response streaming.

It does not yet define:

- Structured model events.
- Tool-call messages.
- Turn identifiers.
- Tool-result delivery.
- Cancellation messages.
- Typed control events.

These are required for the future agent architecture described later in this document.

---

# 4. C Runtime Architecture

The native runtime is responsible for application initialization, process management, terminal interaction, communication, and output processing.

Source directory:

`src/core/`

## 4.1 Main Entry Point

**Location:** `src/main.c`

Responsibilities:

- Initialize configuration.
- Validate command-line arguments.
- Launch the Python backend.
- Wait for backend readiness.
- Establish the TCP connection.
- Start the runtime engine.
- Handle application shutdown.
- Release allocated resources.

The entry point coordinates the major components but does not implement their internal functionality.

## 4.2 Command Manager

**Location:** `src/core/commands/`

Files:

- `command.c`
- `command.h`

The command manager validates the initial command-line arguments and identifies the requested operation.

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

Currently recognized commands:

```text
--config
exit
--start
```

## 4.3 Runtime Engine

**Location:** `src/core/engine/`

Files:

- `engine.c`
- `engine.h`

The current runtime engine manages the interactive terminal loop.

Its responsibilities include:

- Reading user input.
- Handling `/exit`.
- Creating the output formatter.
- Sending user messages to the backend.
- Receiving streamed response chunks.
- Forwarding response chunks to the formatter.
- Completing and destroying the formatter.

### Current request flow

```c
IRUSFormatter *formatter =
    formatter_create(terminal_output, NULL);

if (formatter == NULL)
{
    printf("[IRUS] Formatter initialization failed.\n");
    break;
}

int result = send_message(
    input,
    format_stream,
    formatter
);

if (result == 0)
    result = formatter_finish(formatter);

formatter_destroy(formatter);
```

The current engine is a synchronous request/response coordinator.

It does not yet implement an agent loop or MCP orchestration.

The planned architecture will extend its responsibilities.

## 4.4 Connection Manager

**Location:** `src/core/IPC/`

Files:

- `connection_manager.c`
- `connection_manager.h`

Responsibilities:

- Establish the backend connection.
- Send framed requests.
- Receive framed response data.
- Handle partial socket reads and writes.
- Deliver response chunks through callbacks.
- Detect response termination.

The connection manager should remain independent of terminal formatting and tool execution.

Its responsibility is communication, not interpretation of application-level actions.

## 4.5 Formatter

**Location:** `src/core/utils/`

Files:

- `formatter.c`
- `formatter.h`
- `formatter_config.h`

The formatter processes streamed model output and converts it into terminal-friendly text.

Supported formatting includes:

- Bold and italic text.
- Underline and strikethrough.
- Headings.
- Lists.
- Tables.
- Links.
- Inline code.
- Code blocks.
- Syntax highlighting.
- Mathematical expressions.
- ANSI terminal styling.

### Output pipeline

```text
Python LLM Response
        |
        v
Connection Manager
        |
        v
format_stream()
        |
        v
formatter_write()
        |
        v
terminal_output()
        |
        v
fwrite()
        |
        v
Terminal
```

The actual terminal output callback is:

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

### Architectural boundary

The formatter is exclusively responsible for user-facing text presentation.

It must not interpret or execute MCP tool calls, process internal control messages, or manage runtime orchestration.

## 4.6 Configuration Manager

**Location:** `src/core/init/`

Files:

- `config.c`
- `config.h`
- `validator.c`
- `validator.h`
- `data_retrieval.c`
- `data_retrieval.h`

Responsibilities:

- Load application configuration.
- Parse JSON configuration.
- Validate configuration structures.
- Retrieve configuration values.

Configuration currently includes:

- Application name.
- Application version.
- Backend address.
- Backend port.
- Formatter options.

The configuration file is:

`config/default.json`

The project uses cJSON for parsing.

## 4.7 JSON Parser

**Location:** `src/core/utils/`

Files:

- `json_parser.c`
- `json_parser.h`

The JSON parser provides a small abstraction around cJSON.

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

This component can also support future structured IPC message parsing.

## 4.8 Logger

**Location:** `src/core/utils/`

Files:

- `logger.c`
- `logger.h`

The logger provides centralized logging for runtime subsystems.

Current modules include:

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

### Logging architecture

`main.log` is the master log.

Every event should be recorded in the master log and in the corresponding subsystem log.

For example:

```text
logs/
├── main.log
├── config.log
├── validation.log
├── engine.log
├── cli.log
├── server.log
├── recovery.log
└── ipc.log
```

The logger creates the `logs/` directory when necessary.

---

# 5. Python Backend Architecture

The Python backend currently provides model integration and conversation processing.

Source directory:

`src/IPC/`

## 5.1 Connection Pool

**Location:** `src/IPC/connection_pool.py`

Despite its name, the current implementation processes accepted connections sequentially. It does not yet implement a concurrent connection pool.

Responsibilities:

- Create the TCP listening socket.
- Accept C runtime connections.
- Read length-prefixed requests.
- Retrieve conversation history.
- Save incoming user messages.
- Invoke the LLM integration.
- Stream model output to C.
- Save completed assistant responses.

### Current request workflow

```text
C Runtime
    |
    v
TCP Request
    |
    v
Connection Pool
    |
    v
Read User Prompt
    |
    v
MemoryEngine.get_context()
    |
    v
MemoryEngine.save_conv("user", prompt)
    |
    v
llm_response()
    |
    v
Stream Generated Text
    |
    v
Send TCP Frames
    |
    v
MemoryEngine.save_conv("assistant", response)
    |
    v
Send End-of-Response Frame
```

The current implementation retrieves history before adding the current prompt to HotMemory.

This is intentional because the LLM function receives the current prompt separately.

## 5.2 LLM Integration

**Location:** `src/IPC/model/llm_con.py`

The current model integration uses the Ollama Python package.

Default model:

```python
qwen3.5:4b
```

The current implementation:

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

### Current responsibilities

- Construct the model context.
- Include conversation history.
- Send prompts to Ollama.
- Stream generated text.
- Support the `/think` prefix.

### Current limitations

The implementation currently uses Ollama's text-generation interface.

It does not yet implement:

- Structured tool calling.
- MCP integration.
- Typed model events.
- Agent-loop orchestration.
- Tool-result continuation.

These capabilities belong to the planned architecture.

---

# 6. Conversation Memory Architecture

The memory subsystem is implemented in Python.

Source directory:

`src/memory/`

```text
memory/
├── __init__.py
├── hot_memory.py
├── memory_engine.py
├── persistence_worker.py
└── utils/
    └── conv_manager.py
```

## 6.1 Core Design

IRUS uses two storage layers:

1. HotMemory — unpersisted messages.
2. SQLite — persisted conversation history.

The fundamental relationship is:

**HotMemory + SQLite = Full Conversation Context**

HotMemory acts as an unbounded buffer between incoming conversation processing and persistent database storage.

A background worker transfers messages from HotMemory into SQLite.

## 6.2 HotMemory

**Location:** `src/memory/hot_memory.py`

HotMemory uses a thread-safe `collections.deque`.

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
```

### Responsibilities

- Hold messages awaiting persistence.
- Preserve insertion order.
- Provide synchronized access.
- Notify the persistence worker when messages arrive.

### Design decisions

- HotMemory has no maximum capacity.
- Messages are not discarded due to buffer limits.
- The persistence worker always processes the oldest message.
- A message remains in HotMemory until its database write succeeds.
- There is no separate write queue.

HotMemory itself is the persistence worker's work queue.

## 6.3 PersistenceWorker

**Location:** `src/memory/persistence_worker.py`

PersistenceWorker runs in a background Python thread.

Its responsibilities:

1. Wait for messages in HotMemory.
2. Select the oldest message.
3. Write it to SQLite.
4. Commit the database transaction.
5. Remove the message from HotMemory only after successful persistence.
6. Retain the message when persistence fails.

Core implementation:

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

### Consistency requirements

The worker holds the HotMemory condition lock during:

- Selecting the oldest message.
- Committing the database write.
- Removing the persisted message.

Context retrieval must use the same lock while reading database history and HotMemory.

This ensures that a message is not omitted or duplicated while moving between the two storage layers.

### Failure handling

If the database write fails, the message remains in HotMemory.

It can be retried later.

The current retry and shutdown implementation still requires improvement; in particular, a persistent write failure can prevent the worker from stopping.

## 6.4 ConvManager

**Location:** `src/memory/utils/conv_manager.py`

ConvManager handles SQLite operations.

Responsibilities:

- Initialize SQLite connections.
- Create conversation tables.
- Store messages.
- Retrieve conversation history.
- Check table existence.
- Close database connections.

The caller specifies the table name.

Example schema:

```sql
CREATE TABLE IF NOT EXISTS personal_conv (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    session_id TEXT NOT NULL,
    role TEXT NOT NULL,
    content TEXT NOT NULL,
    timestamp DATETIME DEFAULT CURRENT_TIMESTAMP
);
```

Multiple conversation tables can exist in the same database.

The design allows different memory managers to own different tables and schemas.

## 6.5 MemoryEngine

**Location:** `src/memory/memory_engine.py`

MemoryEngine coordinates the complete memory subsystem.

Responsibilities:

- Generate a unique session ID.
- Initialize HotMemory.
- Initialize PersistenceWorker.
- Save conversation messages.
- Retrieve complete conversation context.
- Shut down persistence.

Session IDs are generated using UUID:

```python
self.session_id = str(uuid.uuid4())
```

### Full context retrieval

The MemoryEngine combines persisted history and unpersisted messages:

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

    return [
        {
            "role": message["role"],
            "content": message["content"]
        }
        for message in db_history
    ] + hot_history
```

### SQLite connection ownership

The persistence worker and MemoryEngine use separate SQLite connections.

Each connection is owned by its respective execution context.

SQLite commits occur before HotMemory removes a message.

### Memory architecture

```text
              MemoryEngine
                   |
          +--------+--------+
          |                 |
          v                 v
      HotMemory          SQLite
          |                 ^
          |                 |
          v                 |
  PersistenceWorker -------+
          |
          v
   Successful commit
          |
          v
 Remove oldest message
```

The memory monitor on port `65433` is a development utility used to inspect HotMemory. It is not part of the primary runtime protocol.

---

# 7. Planned Architecture: MCP Engine

The MCP Engine is a planned core component of IRUS.

It will be written in C and will act as the client-side implementation for all connected MCP servers.

It is not intended to be a separate MCP server process in the initial architecture.

## 7.1 Purpose

The MCP Engine provides a centralized mechanism for discovering, managing, validating, and executing external tools.

Potential MCP servers include:

- Codebase Intelligence.
- Filesystem.
- Git.
- Terminal.
- Database.
- Other custom or third-party services.

The MCP Engine must remain independent of individual server implementations.

It should be possible to connect new MCP servers without modifying the fundamental engine architecture.

## 7.2 Responsibilities

| Component | Responsibility |
|---|---|
| MCP Engine | Coordinates MCP operations |
| MCP Client | Communicates with MCP servers |
| Server Manager | Manages server connections and lifecycle |
| Tool Registry | Maintains discovered tool metadata |
| Tool Discovery | Finds relevant tools |
| Security Manager | Authorization and security policies |
| Execution Manager | Validates and routes tool execution |
| Protocol Handler | Handles MCP protocol messages |

These are proposed logical responsibilities. Their final module boundaries will be determined during implementation.

## 7.3 Tool Discovery

MCP servers expose tools through the MCP protocol.

A tool definition includes its name, description, and input schema.

Example:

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

The LLM does not need to know how the tool is implemented internally.

It only needs the tool definition and its input schema.

## 7.4 Tool Registry and Context-Window Management

The MCP Engine may eventually manage hundreds or thousands of tools.

Sending every tool definition to the LLM on every request would waste context-window capacity.

Therefore:

- The complete tool registry remains inside MCP Engine.
- Tool Discovery identifies relevant capabilities.
- Only relevant, authorized tool definitions are supplied to the model.
- A token budget limits the amount of tool metadata exposed per request.

Possible discovery mechanisms include metadata filtering and semantic retrieval.

Tool discovery and tool execution are separate responsibilities.

## 7.5 Security

The LLM is not an authorization authority.

The MCP Engine must independently validate every requested operation.

Security responsibilities include:

- Server authorization.
- Tool authorization.
- Argument validation.
- Workspace restrictions.
- Filesystem permissions.
- Execution policies.
- Approval requirements.
- Validation of tool results.

The model can request an action, but it cannot grant itself permission to perform that action.

---

# 8. Planned Architecture: C-Controlled Agent Loop

A major architectural evolution is planned.

The current Python backend performs model generation after receiving a user prompt.

In the target architecture, the C runtime will control the complete agent execution cycle.

**C orchestrates. Python provides model inference and memory. MCP Engine manages tools.**

## 8.1 Target Process Architecture

The initial target architecture retains two processes and one primary C/Python TCP connection.

```text
                 TERMINAL / UI
                       |
                       v
              +------------------+
              |    C RUNTIME     |
              |                  |
              |    Agent Loop    |
              |                  |
              | Response Router |
              +--------+---------+
                       |
             +---------+---------+
             |                   |
             v                   v
      +-------------+     +---------------+
      | IRUSFormatter|     |  MCP Engine   |
      |             |     |               |
      | Text Output |     | Tool Registry |
      |             |     | Discovery     |
      +-------------+     | Security      |
                          | Execution     |
                          +-------+-------+
                                  |
                                  v
                           +-------------+
                           | MCP Servers |
                           +-------------+

                       |
                       |
                  TCP / IPC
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

The MCP Engine runs inside the C runtime process.

MCP servers are independent external processes or services.

Python does not connect directly to MCP servers and does not control MCP execution.

## 8.2 Component Responsibilities

| Component | Language | Responsibility |
|---|---|---|
| Runtime | C | Application lifecycle |
| Agent Loop | C | Agent orchestration |
| Response Router | C | Routes backend events |
| MCP Engine | C | Tool management and execution |
| Tool Registry | C | Discovered tool metadata |
| Security Manager | C | Authorization and policies |
| LLM Adapter | Python | Model inference |
| Memory Engine | Python | Conversation persistence |
| Formatter | C | User-facing text output |
| MCP Servers | Independent | External capabilities |

## 8.3 Agent Execution Workflow

Consider a user request:

```text
Find where authentication is implemented in this project.
```

The target workflow is:

```text
User Request
     |
     v
C Agent Loop
     |
     v
MCP Tool Discovery
     |
     v
Select Relevant Tools
     |
     v
Send Request + Tool Definitions
to Python Backend
     |
     v
LLM Inference
     |
     v
Structured Model Event
     |
     +-------------------+
     |                   |
     v                   v
   TEXT               TOOL CALL
     |                   |
     v                   v
 Formatter           MCP Engine
     |                   |
     v                   v
 Terminal            Validation
                         |
                         v
                      Execution
                         |
                         v
                     MCP Server
                         |
                         v
                      Tool Result
                         |
                         v
                    C Agent Loop
                         |
                         v
                  Python Backend
                         |
                         v
                        LLM
```

The cycle repeats until the model completes its response or an execution limit is reached.

### Important distinction

Python reports what the model wants to do.

C decides what happens next.

The model must never bypass the MCP Engine to communicate directly with MCP servers.

## 8.4 Response Routing

The current formatter receives all model output as text.

The future architecture requires typed response events.

Conceptual event types include:

- `text_delta`
- `tool_call`
- `done`
- `error`

Example text event:

```json
{
    "type": "text_delta",
    "turn_id": "turn-001",
    "content": "I will inspect the source files."
}
```

Example tool-call event:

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

The C runtime dispatches events:

```text
Incoming Backend Event
          |
          v
    Response Router
          |
     +----+----+
     |         |
     v         v
    TEXT    TOOL CALL
     |         |
     v         v
 Formatter  MCP Engine
     |         |
     v         v
 Terminal   Execution
```

These event structures are illustrative. The final IPC protocol has not yet been implemented.

## 8.5 Why C Controls the Agent Loop

This design establishes a clear separation between inference and execution.

The C runtime controls:

- When model inference starts.
- Which tools are exposed to the model.
- Which tool requests are permitted.
- When tools execute.
- How tool results return to the model.
- When a turn completes.
- Execution limits and cancellation.

Python provides:

- Model inference.
- Model-specific response handling.
- Conversation memory.
- Persistent storage.

This makes the LLM backend replaceable without redesigning the MCP Engine or runtime orchestration.

---

# 9. Planned IPC Evolution

The existing TCP connection will initially remain the primary communication channel between C and Python.

However, its application-level protocol must evolve from text-only streaming to typed communication.

The protocol will need to support:

- Model requests.
- Text streaming.
- Tool-call events.
- Tool results.
- Turn completion.
- Errors.
- Cancellation.
- Request and turn identifiers.

The transport should continue to use explicit framing because TCP does not preserve message boundaries.

A possible interaction is:

```text
C Runtime
    |
    | Model request + selected tool definitions
    v
Python Backend
    |
    v
LLM
    |
    | Stream text / tool-call events
    v
C Runtime
    |
    +---- Text -> Formatter
    |
    +---- Tool call -> MCP Engine
                         |
                         v
                     MCP Server
                         |
                         v
                      Tool Result
                         |
                         v
                     C Runtime
                         |
                         | Continuation + tool result
                         v
                    Python Backend
                         |
                         v
                        LLM
```

The protocol must define how a model round ends, how tool results are returned, and how generation resumes.

It must also account for:

- Turn IDs.
- Request IDs.
- Message ordering.
- Maximum payload sizes.
- Timeouts.
- Cancellation.
- Error propagation.
- Shutdown behavior.

The current synchronous `send_message()` interface is not yet sufficient for this complete workflow. Its evolution must be designed before implementing the agent loop.

---

# 10. Current Project Structure

```text
IRUS/
│
├── Makefile
├── CMakeLists.txt
├── README.md
├── Architecture.md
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
├── build/
│   └── irus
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

The structure above represents the current source organization. The MCP Engine and other planned components will be introduced as their implementation progresses.

---

# 11. Build and Execution

## 11.1 Build System

The current build system is GNU Make.

The project uses GCC with C17:

```makefile
CC = gcc

CFLAGS = -Wall -Wextra -Wpedantic -std=c17 -Isrc
LDFLAGS = -lcjson
```

Build:

```bash
make
```

Clean build:

```bash
make clean
make
```

Output:

```text
build/irus
```

The current `CMakeLists.txt` is empty. GNU Make is the active build system.

## 11.2 Run

Start IRUS:

```bash
./build/irus --start
```

The runtime launches the Python backend automatically.

The Python backend can also be started manually for development:

```bash
python3 src/IPC/connection_pool.py
```

## 11.3 External Dependencies

The current project requires:

- Linux.
- GCC with C17 support.
- GNU Make.
- Python 3.
- cJSON development library.
- Ollama.
- An available Ollama model.
- The Python `ollama` package.

A Python dependency manifest is not currently included in the repository.

---

# 12. Current Development Limitations

The following points describe known limitations of the current implementation.

They should not be confused with intended architectural behavior.

## C Runtime

- Terminal input uses a fixed 256-byte buffer.
- The runtime interaction loop is synchronous.
- The connection manager maintains a single global socket.
- Incoming frames are limited to 1 MiB.
- The connection manager currently supports text-oriented request/response streaming.
- No typed response dispatcher exists.
- No C-controlled agent loop exists.
- No MCP Engine exists yet.

## Python Backend

- Connections are processed sequentially.
- The current LLM integration returns text chunks.
- No structured tool-call protocol exists.
- No MCP integration exists.
- The memory monitor is intended for development inspection.

## Memory

- HotMemory is unbounded.
- PersistenceWorker uses a background thread.
- SQLite connections are owned separately by the persistence and retrieval components.
- A persistent database failure can prevent clean worker shutdown.
- Retry and worker initialization handling need further review.

## Configuration

- `init_config()` currently validates application name and version.
- The complete `irus_config_validate()` routine is not invoked by the current main startup flow.
- Formatter configuration loading is not explicitly performed by the current startup flow.

## Tests

The repository contains HotMemory and persistence tests.

The current persistence test file references an older queue-based API, including `write_queue`, and does not match the present PersistenceWorker interface.

The tests therefore require updating to reflect the current implementation.

---

# 13. Architectural Principles for Future Development

The following principles should guide future contributions.

### Separation of responsibilities

Each component should have a clearly defined responsibility.

Avoid placing unrelated functionality inside `engine.c` or other central modules.

### Native orchestration

C is the owner of runtime orchestration and, in the planned architecture, the agent execution loop.

### Replaceable inference backend

The runtime should not depend on Ollama-specific behavior.

Model-specific integration belongs behind the Python LLM adapter.

### Centralized tool execution

All MCP interactions must pass through the C MCP Engine.

The LLM must not communicate directly with MCP servers.

### Memory consistency

HotMemory and SQLite together represent the complete conversation context.

A message must not be removed from HotMemory before its database write succeeds.

### Explicit communication protocols

All IPC messages must have defined framing and semantics.

Do not rely on natural-language text or arbitrary chunk boundaries to identify internal control events.

### Security by design

Tool requests generated by a model must be treated as untrusted input.

Authorization and execution policies belong to the MCP Engine.

### Incremental development

New functionality should be integrated without unnecessarily rewriting existing components.

---

# 14. Future Architectural Direction

The long-term direction is to evolve IRUS into a modular AI runtime with independently managed capabilities.

Potential future components include:

- C-controlled Agent Engine.
- MCP Engine.
- Tool Discovery and Registry.
- Security and Authorization Manager.
- Codebase Intelligence.
- Filesystem Intelligence.
- Git Integration.
- Terminal Execution.
- Additional memory systems.
- Multiple LLM providers.
- Background runtime operation.
- CLI and graphical interfaces.

The initial MCP implementation should remain inside the C runtime.

A separate MCP service or executor process may become useful if future requirements demand stronger isolation, independent deployment, or access from external applications. It is not required by the current architecture.

---

# 15. Architecture Summary

The current architecture is:

**Two processes: C Runtime + Python Backend.**

The C runtime launches Python, establishes a TCP connection, sends user prompts, and displays streamed model output.

Python manages Ollama integration and conversation memory.

The planned architecture is:

**C Runtime + C Agent Loop + C MCP Engine + Python Inference/Memory Backend + Independent MCP Servers.**

The C runtime will control the agent execution cycle.

The MCP Engine will own tool discovery, validation, authorization, and execution.

Python will provide model inference and conversation memory without directly communicating with MCP servers.

The formatter will remain dedicated to user-facing text output.

This separation establishes IRUS as a native C-based AI runtime with replaceable backend services and extensible external capabilities.

---

*This document describes the architecture as of the current development stage. Sections explicitly marked as planned represent the intended design and should not be interpreted as implemented functionality. Implementation details should always be verified against the source code.*
