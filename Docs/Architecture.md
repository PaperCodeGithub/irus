# IRUS Architecture

## 1. Target design

![Architecture](docs/architecture.png)

The design has two halves: the **Tool-Agent flow** (input, model, tools) and the **Memory flow** (storage and context). The diagram labels the first as C; in the code, its Server Handler and LLM Engine are Python.

| Part of diagram | Status |
|---|---|
| CLI Handler, TCP layer, Server Handler, LLM Engine | Implemented |
| Tool Manager, MCP client | Implemented |
| Security Checker | Partial: shell commands only |
| Sub Agents | Planned |
| Memory Engine, Context Handler, Hot Memory | Implemented |
| Overflow handling by token window | Planned |
| Episodic Memory | Implemented; no search and load |
| Semantic Memory, Memory Agent | Implemented; stores facts |
| Procedural Memory | Implemented |
| Multiple asynchronous workers | One persistence thread today |

## 2. Current runtime

```mermaid
flowchart LR
  U[User: text or voice] --> C[C runtime]
  C <-->|framed JSON over TCP| P[Python connection pool]
  P --> S[Server Handler]
  S --> L[LLM Engine]
  L --> M[Ollama or Gemini]
  S --> ME[Memory Engine]
  C --> T[Tool Manager]
  T --> B[Built-in tools]
  T --> X[MCP servers over stdio]
```

### Startup

1. C loads `config/default.json`, then the MCP registry.
2. C starts `src/IPC/connection_pool.py` and waits for the port.
3. Python opens the memory stores and starts the persistence thread.
4. C sends an `initialize` event with the active model and tool schemas.

## 3. Protocol

Each message is a 4-byte big-endian length followed by UTF-8 JSON. C rejects incoming frames above 1 MiB.

| Type | Direction | Purpose |
|---|---|---|
| `initialize` | C → Python | Model settings and tools |
| `prompt` | C → Python | User input |
| `text_delta` | Python → C | Streamed text |
| `tool_call` | Python → C | Tool name and arguments |
| `tool_result` | C → Python | Output or error |
| `tool_result_set` | C → Python | Result of `get_mcp_tools` |
| `error` | Python → C | Error message |
| `done` | Python → C | Turn finished |

## 4. One turn

1. The Memory Engine builds context, then queues the user message.
2. The LLM Engine orders it: `MODEL.md`, semantic facts, history, new prompt.
3. Text streams to the C formatter.
4. On a tool call, Python pauses, C runs the tool and returns the result, and the model continues.
5. On `done`, the assistant reply is queued for saving.

Python drives the model's tool loop; C executes each tool.

## 5. Components

### C runtime (`src/`)

| Path | Role |
|---|---|
| `main.c` | Startup and cleanup |
| `core/engine/` | Input loop and voice |
| `core/IPC/` | TCP, event handling, server process |
| `core/init/`, `core/commands/` | Configuration and command line |
| `core/utils/` | Formatter, logger, JSON |
| `exec/tool_manager.c` | Tool dispatch |
| `exec/tools/` | Shell, time, skills, MCP wrappers |
| `mcp/` | MCP client and result type |

### Python backend (`src/`)

| Path | Role |
|---|---|
| `IPC/connection_pool.py` | TCP server |
| `workers/server_handler.py` | Event routing |
| `workers/engine/` | Model providers and tool loop |
| `memory/` | Context, stores, persistence, Memory Agent |

## 6. Tools and security

Built-in tools: `get_current_time`, `execute_shell_command`, `discover_mcp`, `get_mcp_tools`, `execute_mcp_tool`, `load_skill`. MCP tools are named `server__tool`. Other names are treated as MCP tools.

MCP flow: the model calls `discover_mcp`, then `get_mcp_tools`, and the returned schemas are added to its tool list. They stay there until restart. Requests time out after 10 seconds.

Shell commands have a 10-second foreground timeout. A list of dangerous command names and some shell operators triggers a `y/n` prompt. This can be bypassed, for example through `bash -c` or `find -delete`.

**Proposed, not implemented:** one approval gate in C for all tool calls. Known read-only operations run directly; everything else asks the user.

## 7. Memory

| Type | Storage | Written | Loaded |
|---|---|---|---|
| Hot | RAM queue | Each user message and final reply | Unsaved messages |
| Episodic | `data/episodic/data.db` | By the persistence thread | Last 10 of this session |
| Semantic | `data/semantic/` | By the Memory Agent | All facts |
| Procedural | `data/procedural_memory/` | By the developer | `MODEL.md` always; skills on demand |

The persistence thread saves a message to SQLite and then runs the Memory Agent on user messages. The agent (`qwen3.5:4b`) can search, add, update and delete facts, and must quote the message as evidence for each change. Its log is `logs/memory_agent.log`.

Tool calls and tool results are not saved.

## 8. Known gaps and next work

1. Central tool approval
2. Graceful shutdown: Python does not handle `SIGTERM`
3. Saving independent of the Memory Agent
4. Retrieval from past sessions
5. A token budget for context and semantic facts
6. Clearing discovered MCP tools
7. Sub-agents