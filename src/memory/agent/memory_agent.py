
import ollama
import json
import uuid

from memory.utils.semantic_memory import SemanticMemory


class MemoryAgent:

    def __init__(self, model, semantic_memory, think=False, keep_alive=-1):
        self.model = model
        self.think = think
        self.keep_alive = keep_alive

        self.semantic_memory = semantic_memory

        self.tools = [
            {
                "type": "function",
                "function": {
                    "name": "search_memory",
                    "description": "Search semantic memory for knowledge related to a query.",
                    "parameters": {
                        "type": "object",
                        "properties": {
                            "query": {
                                "type": "string",
                                "description": "The natural-language search query."
                            },
                            "n_results": {
                                "type": "integer",
                                "description": "Maximum number of results."
                            }
                        },
                        "required": ["query", "n_results"]
                    }
                }
            },
            {
                "type": "function",
                "function": {
                    "name": "get_memory",
                    "description": "Retrieve a semantic memory using its ID.",
                    "parameters": {
                        "type": "object",
                        "properties": {
                            "memory_id": {"type": "string"}
                        },
                        "required": ["memory_id"]
                    }
                }
            },
            {
                "type": "function",
                "function": {
                    "name": "add_memory",
                    "description": "Create a new semantic memory.",
                    "parameters": {
                        "type": "object",
                        "properties": {
                            "document": {"type": "string"},
                            "metadata": {"type": "object"}
                        },
                        "required": ["document", "metadata"]
                    }
                }
            },
            {
                "type": "function",
                "function": {
                    "name": "update_memory",
                    "description": "Update an existing semantic memory.",
                    "parameters": {
                        "type": "object",
                        "properties": {
                            "memory_id": {"type": "string"},
                            "document": {"type": "string"},
                            "metadata": {"type": "object"}
                        },
                        "required": ["memory_id", "document", "metadata"]
                    }
                }
            },
            
        ]

    def initialize(self):
        self.semantic_memory.initialize()

    def _execute_tool(self, name, arguments):

        if name == "search_memory":
            return self.semantic_memory.search_memory(**arguments)

        elif name == "get_memory":
            return self.semantic_memory.get_memory(**arguments)

        elif name == "add_memory":
            memory_id = str(uuid.uuid4())

            self.semantic_memory.add_memory(
                memory_id=memory_id,
                **arguments
            )

            return {"success": True, "memory_id": memory_id}

        elif name == "update_memory":
            return self.semantic_memory.update_memory(**arguments)

        return {"error": f"Unknown tool: {name}"}

    def process(self, message):

        messages = [
            {
                "role": "system",
                "content": (
                    "You are the IRUS Memory Agent. Your responsibility is "
                    "to maintain useful long-term semantic knowledge.\n"
                    "Analyze each incoming message. Search existing memories "
                    "to identify related knowledge. Create new memories when "
                    "necessary and update existing memories when new "
                    "information extends or corrects them. Ignore messages "
                    "that contain no useful long-term knowledge.\n"
                    "Preserve source message references in metadata. "
                    "Never invent source message IDs."
                )
            },
            {
                "role": "user",
                "content": json.dumps(message)
            }
        ]

        while True:
            response = ollama.chat(
                model=self.model,
                messages=messages,
                tools=self.tools,
                think=self.think,
                keep_alive=self.keep_alive
            )

            assistant_message = response["message"]
            messages.append(assistant_message)

            if not assistant_message.get("tool_calls"):
                return assistant_message.get("content", "")

            for tool_call in assistant_message["tool_calls"]:
                function = tool_call["function"]

                result = self._execute_tool(
                    function["name"],
                    function["arguments"]
                )

                messages.append({
                    "role": "tool",
                    "content": json.dumps(result)
                })

    def close(self):
        self.semantic_memory.close()
