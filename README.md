# IRUS

**Integrated Runtime for Universal Services**

IRUS is a modular AI runtime designed to provide a foundation for running AI-powered services through a native C application and a Python-based backend.

It combines a C runtime, inter-process communication, language model integration, and a persistent conversation memory system to create a lightweight, extensible AI environment.

***Check the project context and architecture by following this guide:*** [Architecture.md](https://github.com/PaperCodeGithub/irus/blob/main/Docs/Architecture.md)

---

## Features

- **C Runtime:** Native runtime implementation written in C17.
- **Python Backend:** Handles AI processing, conversation management, and backend services.
- **LLM Integration:** Connects to locally running language models through Ollama.
- **TCP Communication:** Uses socket-based communication between the C runtime and Python backend.
- **Streaming Responses:** Transfers generated responses incrementally instead of waiting for the complete output.
- **Conversation Memory:** Maintains conversation context across multiple interactions.
- **Hot Memory:** Temporarily stores recent messages in memory.
- **Persistent Storage:** Uses SQLite to persist conversation history.
- **Background Persistence:** A dedicated PersistenceWorker transfers messages from HotMemory to SQLite.

## Architecture

IRUS separates the native runtime from the AI backend.

```text
                 IRUS Runtime
                      |
                   Engine
                      |
               Connection Manager
                      |
                 TCP Socket
                      |
             Python Connection Pool
                      |
                Memory Engine
                 /          \
           HotMemory      SQLite
                 \          /
              Full Context
                      |
                 LLM Engine
                      |
                   Ollama
                      |
               Streaming Output
                      |
                 TCP Socket
                      |
                 C Runtime
                      |
                  Terminal
```

### Core Components

| Component | Responsibility |
|---|---|
| C Runtime | Main native application and runtime control. |
| Connection Manager | Handles communication with the Python backend. |
| Connection Pool | Manages incoming client connections. |
| Memory Engine | Coordinates conversation memory and persistence. |
| HotMemory | Holds messages awaiting persistence. |
| PersistenceWorker | Transfers messages from HotMemory into SQLite. |
| ConvManager | Handles SQLite conversation operations. |
| LLM Engine | Communicates with the configured language model. |
| Formatter | Processes and formats generated output. |

## Conversation Memory

IRUS uses a combination of in-memory storage and SQLite persistence.

### HotMemory

HotMemory stores incoming conversation messages in a thread-safe deque.

It acts as a temporary buffer between conversation processing and database persistence.

### PersistenceWorker

A dedicated background thread handles persistence:

1. Waits for messages in HotMemory.
2. Picks the oldest message.
3. Stores the message in SQLite.
4. Removes the message from HotMemory only after successful persistence.

If persistence fails, the message remains in HotMemory for retry.

### Full Context

The Memory Engine reconstructs conversation context by combining:

- Persisted messages from SQLite.
- Messages currently held in HotMemory.

The resulting context is maintained in chronological order.

```text
Full Conversation Context
          |
          +---- SQLite History
          |
          +---- HotMemory Messages
```

This design allows conversation processing and database persistence to operate independently while maintaining a consistent conversation history.

## Technology Stack

| Technology | Purpose |
|---|---|
| C (C17) | Native runtime |
| Python | Backend services |
| TCP Sockets | Inter-process communication |
| SQLite | Persistent conversation storage |
| Ollama | Local LLM inference |
| pthreads / Python threading | Concurrent background operations |

## Project Structure

```text
IRUS
├── build
│   └── irus
├── CMakeLists.txt
├── config
│   └── default.json
├── logs
│   ├── main.log
│   └── server.log
├── Makefile
├── README.md
├── src
│   ├── core
│   │   ├── commands
│   │   │   ├── command.c
│   │   │   └── command.h
│   │   ├── engine
│   │   │   ├── engine.c
│   │   │   └── engine.h
│   │   ├── init
│   │   │   ├── config.c
│   │   │   ├── config.h
│   │   │   ├── data_retrieval.c
│   │   │   ├── data_retrieval.h
│   │   │   ├── validator.c
│   │   │   └── validator.h
│   │   ├── IPC
│   │   │   ├── connection_manager.c
│   │   │   ├── connection_manager.h
│   │   │   └── server
│   │   │       ├── server_launcher.c
│   │   │       └── server_launcher.h
│   │   └── utils
│   │       ├── formatter.c
│   │       ├── formatter_config.h
│   │       ├── formatter.h
│   │       ├── json_parser.c
│   │       ├── json_parser.h
│   │       ├── logger.c
│   │       └── logger.h
│   ├── interface
│   │   ├── cli.c
│   │   └── slide.c
│   ├── IPC
│   │   ├── connection_pool.py
│   │   └── model
│   │       ├── llm_con.py
│   │       └── __pycache__
│   │           └── llm_con.cpython-313.pyc
│   ├── main.c
│   └── memory
│       ├── hot_memory.py
│       ├── __init__.py
│       ├── memory_engine.py
│       ├── persistence_worker.py
│       ├── __pycache__
│       │   ├── hot_memory.cpython-313.pyc
│       │   ├── __init__.cpython-313.pyc
│       │   ├── memory_engine.cpython-313.pyc
│       │   └── persistence_worker.cpython-313.pyc
│       └── utils
│           ├── conv_manager.py
│           └── __pycache__
│               └── conv_manager.cpython-313.pyc
└── tests
    ├── test_hot_memory.py
    └── unit
        ├── __pycache__
        │   ├── test_persistence.cpython-313.pyc
        │   └── test_persistence.cpython-313-pytest-9.0.2.pyc
        └── test_persistence.py

23 directories, 48 files

```

*The structure above represents the current architectural organization; individual files and directories may evolve during development.*

## Requirements

- Linux environment
- GCC with C17 support
- GNU Make
- Python 3
- Ollama
- A locally available Ollama model
- Python dependencies required by the backend

### Setup and Installation

Follow these steps to build and run IRUS on Linux.

### 1. Clone the Repository

```bash
git clone <repository-url>
cd IRUS
```

### 2. Install System Dependencies

Install GCC, Make, Python, and Git.

**Ubuntu / Debian:**

```bash
sudo apt update
sudo apt install build-essential python3 python3-pip python3-venv git
```

### 3. Set Up the Python Environment

Create and activate a virtual environment:

```bash
python3 -m venv .venv
source .venv/bin/activate
```

Install the Python dependencies:

```bash
pip install -r requirements.txt
```

### 4. Install and Configure Ollama

Install Ollama from its official website:

https://ollama.com/

Start the Ollama service:

```bash
ollama serve
```

Open another terminal and download the model you intend to use:

```bash
ollama pull gemma3
```

Make sure the model name in your IRUS configuration matches the model you downloaded.

### 5. Configure IRUS

Before launching, configure the required runtime and backend settings.

Ensure that:
- The Python interpreter points to the intended Python environment.
- The backend connection settings match the C runtime.
- The Ollama host and model are configured correctly.
- The conversation database path is valid.
- Required configuration files are present.

### 6. Build IRUS

From the project root, run:

```bash
make
```

To rebuild from scratch:

```bash
make clean
make
```

### 7. Launch IRUS

Start the runtime:

```bash
./build/irus --start
```

The startup process performs the following operations:

1. Loads and validates the runtime configuration.
2. Launches the Python connection pool as a separate process.
3. Starts the backend TCP server.
4. Initializes the conversation memory engine.
5. Starts the background persistence worker.
6. Waits for the backend to become ready.
7. Establishes the C-to-Python connection.
8. Starts accepting terminal input.

Once initialization succeeds, the terminal becomes ready for interaction.

### 8. Interact with IRUS

You can now enter prompts directly into the terminal:

```text
>> Hey!
Hello! How can I help you?

>> My name is Aritra.
Nice to meet you, Aritra!

>> What is my name?
Your name is Aritra.
```

Responses are streamed from the Python backend to the C runtime.

### 9. Stop IRUS

Use the runtime's supported shutdown mechanism or terminate it with `Ctrl+C`.

The backend should shut down its memory persistence worker and close its database connection cleanly.

---

## Runtime Services

IRUS currently uses the following local services:

| Service | Address | Purpose |
|---|---|---|
| Backend TCP server | `127.0.0.1:65432` | C-to-Python communication |
| Memory monitor | `127.0.0.1:65433` | HotMemory inspection during development |
| Ollama | `127.0.0.1:11434` | Local LLM inference |

The Memory Monitor is a development/debugging service and is not required for normal conversation processing.

## Troubleshooting

**Backend connection failed**
- Check whether the Python backend started successfully.
- Verify the configured host and port.
- Ensure the ports are not occupied by other processes.

**Model unavailable**
- Check whether Ollama is running.
- Verify that the configured model has been downloaded.
- Check the model name used by the backend.

**Python module not found**
- Activate the virtual environment.
- Install dependencies from `requirements.txt`.
- Verify the Python interpreter configured in the runtime.

**Conversation history missing**
- Verify the database path used by MemoryEngine and PersistenceWorker.
- Ensure both components use the same database and table.
- Check the persistence worker logs for SQLite errors.

## Development Status

IRUS is under active development.

Current development focuses on:

- Runtime and backend integration.
- Reliable TCP communication.
- Conversation memory management.
- Background database persistence.
- LLM integration and response streaming.
- Output formatting.

## Vision

IRUS aims to evolve into a modular runtime capable of hosting and coordinating different AI-powered services.

The long-term goal is to establish a flexible foundation where AI models, memory systems, communication interfaces, and other services can operate together within a unified runtime proactive environment.

---

**IRUS — Integrated Runtime for Universal Services.**
