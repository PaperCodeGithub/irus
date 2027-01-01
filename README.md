# IRUS: Integrated Runtime for Universal Services

A personal AI agent with a native C runtime and a Python AI backend, connected over local TCP.

![IRUS architecture](Docs/architecture.png)

*The diagram shows the target design. See [architecture.md](Docs/Architecture.md) for what the code does today.*

## Features

- Text input, or offline English push-to-talk voice input (hold **Right Ctrl**)
- Streaming replies with Markdown formatting in the terminal
- Ollama (local) or Google Gemini models
- Built-in tools: current time, shell commands, skill loading, MCP discovery
- MCP servers over stdio, started when first needed
- Episodic (SQLite), semantic (ChromaDB) and procedural (Markdown) memory

## Requirements

- Linux, a C17 compiler and CMake 3.16+
- Libraries: cJSON, ALSA, sherpa-onnx (C API)
- Python 3.10+ with `ollama`, `chromadb`, `google-genai`, `python-dotenv`
- Ollama with `qwen3.5:4b`. The Memory Agent uses it even when Gemini is the chat model.

## Setup

```bash
python3 -m venv .venv && source .venv/bin/activate
pip install -r requirements.txt
ollama pull qwen3.5:4b

# sherpa-onnx C library and header (one way to get them)
pip install sherpa-onnx
SHERPA=$(python -c "import sherpa_onnx, os; print(os.path.dirname(sherpa_onnx.__file__))")

cmake -S . -B build -DSHERPA_ONNX_ROOT="$SHERPA"
cmake --build build -j
```

On Debian-based systems: `sudo apt install build-essential cmake libcjson-dev libasound2-dev`. Keep the virtual environment active when running, because IRUS starts the server with `python3`.

### `config/default.json`

```json
{
  "name": "IRUS",
  "version": "0.1.0",
  "input": "text",
  "server": { "address": "127.0.0.1", "port": 65432 },
  "models": {
    "ollama": { "provider": "ollama", "name": "qwen3.5:4b", "active": true,
                "api_key": "", "think": false, "keep_alive": -1 },
    "gemini": { "provider": "google", "name": "<gemini-model>", "active": false,
                "api_key": "<key>" }
  }
}
```

Exactly one model must be active. Any `input` value other than `"text"` enables voice. The Python server currently always listens on `127.0.0.1:65432`, so keep those values. Do not commit API keys.

### `config/mcp/mcp.json`

Lists your MCP servers. See [Add a custom MCP server](#add-a-custom-mcp-server).

### Other files

- `config/tools.json`: JSON array of tool schemas sent to the model
- `data/procedural_memory/MODEL.md`: instructions included in every prompt
- `data/procedural_memory/<skill>/SKILL.md`: loaded on demand with `load_skill`

Voice also needs the model in `voice_model/` and the correct keyboard device. Both paths are set in `src/core/engine/engine.c`. Your user needs read access to the input device.

## Run

From the repository root:

```bash
./build/irus --start
```

Type `/exit` (or say "exit") to quit. Add `/think` to a prompt to enable thinking for that turn (Ollama).

## Add a custom MCP server

Add an entry under `servers` in `config/mcp/mcp.json`, then restart IRUS. No code changes are needed.

```json
{
  "servers": {
    "filesystem": {
      "id": "fs",
      "description": "Read, write and list files in my projects folder",
      "transport": "stdio",
      "command": "npx",
      "args": ["-y", "@modelcontextprotocol/server-filesystem", "/path/to/folder"],
      "enabled": true
    },
    "my-server": {
      "id": "my-server",
      "description": "What this server does and when to use it",
      "transport": "stdio",
      "command": "python3",
      "args": ["/path/to/server.py"],
      "env": { "API_KEY": "<key>" },
      "enabled": true
    }
  }
}
```

| Field | Required | Notes |
|---|---|---|
| Entry name | Yes | No `__`, and must not end in `_`. Tools appear as `name__tool`. |
| `id` | Yes | Unique |
| `description` | Yes | The model uses it to choose a server |
| `transport` | Yes | Only `stdio` works |
| `command` | Yes | Program that starts the server |
| `args`, `env` | No | String values only |
| `enabled` | No | Must be `true` to use the server |

One invalid entry stops IRUS from starting. MCP tools run **without asking for approval**, so add only servers you trust.

## Add a skill

A skill is a set of instructions that the model loads only when needed.

1. Create a folder named after the skill. Use only letters, digits, `-` and `_`.

   ```bash
   mkdir -p data/procedural_memory/git-commit
   ```

2. Write the instructions in `SKILL.md` inside it (`data/procedural_memory/git-commit/SKILL.md`):

   ```markdown
   # Git commit

   1. Run `git status` and `git diff --staged`.
   2. Write a subject line under 50 characters, in the imperative mood.
   3. Show me the message and wait for my approval before committing.
   ```

3. Register it in `data/procedural_memory/MODEL.md`. The name must match the folder exactly.

   ```markdown
   ## Skills

   When a request matches a skill below, call `load_skill` with its name and follow the instructions.

   - `git-commit`: use when I ask to commit changes or write a commit message.
   ```

4. Restart IRUS, because `MODEL.md` is read at startup. Later edits to `SKILL.md` apply the next time the skill is loaded.

The model only knows about skills listed in `MODEL.md`, so make each description say **when** to use the skill. `load_skill` must also be listed in `config/tools.json`, as must `discover_mcp` and `get_mcp_tools` for MCP.

## Known limitations

- **The shell approval check is not a sandbox and can be bypassed.** MCP tools run without approval. Use only with trusted servers and non-critical data.
- Messages still waiting to be saved can be lost on exit.
