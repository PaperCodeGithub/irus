
import json

from workers.engine.util.text_stip import TextStrip
from workers.engine.util.history_retainer import HistoryRetainer
from workers.engine.flow.main_engine_loop import (
    OllamaModelEngine,
    GeminiModelEngine
)


class LLMEngine:
    def __init__(self):
        self.provider = None
        self.model = None
        self.api_key = None

        self.do_think = False
        self.keep_alive = -1
        self.thinking_level = "MINIMAL"

        self.tools = []

    def initialize(self, config):
        try:
            event = json.loads(config)
        except (TypeError, json.JSONDecodeError):
            return False

        if not isinstance(event, dict) or event.get("type") != "initialize":
            return False

        model_config = event.get("model")
        tools = event.get("tools")

        if not isinstance(model_config, dict):
            return False

        if not isinstance(tools, list):
            return False

        provider = model_config.get("provider")
        model = model_config.get("name")
        api_key = model_config.get("api_key")

        if not isinstance(provider, str) or not provider:
            return False

        if not isinstance(model, str) or not model:
            return False

        if not isinstance(api_key, str):
            return False

        # Validate provider-specific configuration
        if provider == "ollama":
            think = model_config.get("think")
            keep_alive = model_config.get("keep_alive")

            if not isinstance(think, bool):
                return False

            if (
                not isinstance(keep_alive, (int, float))
                or isinstance(keep_alive, bool)
            ):
                return False

            self.do_think = think
            self.keep_alive = keep_alive

        elif provider == "google":
            if not api_key.strip():
                print(
                    "[IRUS Warning] Google model selected without an API key. "
                    "Gemini requests will fail due to authentication.",
                    "Try change the model and restart IRUS",
                    flush=True
                )
                return False
            
            self.do_think = False
            self.keep_alive = -1

        self.provider = provider
        self.model = model
        self.api_key = api_key
        self.tools = tools

        return True

    def convert_mcp_tools(self, tools):
        if not isinstance(tools, list):
            raise ValueError("MCP tools must be a list")

        converted = []

        for tool in tools:
            if not isinstance(tool, dict) or not isinstance(tool.get("name"), str):
                raise ValueError("Invalid MCP tool definition")

            converted.append({
                "type": "function",
                "function": {
                    "name": tool["name"],
                    "description": tool.get("description", ""),
                    "parameters": tool.get("inputSchema", {
                        "type": "object",
                        "properties": {}
                    })
                }
            })

        return converted

    def append_tools(self, tools):
        if not isinstance(tools, list):
            raise ValueError("Tools must be a list")

        existing = {
            tool.get("function", {}).get("name")
            for tool in self.tools
            if isinstance(tool, dict)
        }

        for tool in tools:
            if not isinstance(tool, dict):
                raise ValueError("Invalid tool definition")

            name = tool.get("function", {}).get("name")

            if name and name not in existing:
                self.tools.append(tool)
                existing.add(name)

    def llm_response(self, text: str, history: dict = None):

        if self.provider is None or self.model is None:
            raise RuntimeError("Model engine is not initialized")

        if not isinstance(history, dict):
            raise ValueError("Invalid conversation history")

        conversation = history.get("history", [])
        semantic_memory = history.get("semantic_memory", {})
        procedural_memory = history.get("procedural_memory", "")

        if not isinstance(conversation, list):
            raise ValueError("Invalid conversation history")

        if not isinstance(semantic_memory, dict):
            raise ValueError("Invalid semantic memory")

        use_think = self.do_think

        tst = TextStrip(text=text)
        cmds, text = tst.strip()

        if not text:
            raise ValueError("Received text is empty")

        if "/think" in cmds:
            use_think = True

        hr = HistoryRetainer(history=conversation).retain(text)

        semantic_memories = semantic_memory.get("documents", [])

        if semantic_memories:
            semantic_context = "\n".join(semantic_memories)

            hr.insert(0, {
                "role": "system",
                "content": (
                    "Relevant information remembered about the user and previous "
                    "interactions:\n" + semantic_context
                )
            })

        if procedural_memory:
            hr.insert(0, {
                "role": "system",
                "content": procedural_memory
            })

        # Initialize provider-specific engine
        if self.provider == "ollama":

            engine = OllamaModelEngine(
                model=self.model,
                messages=hr,
                llm_engine=self,
                think=use_think,
                keep_alive=self.keep_alive
            )

        elif self.provider == "google":

            engine = GeminiModelEngine(
                model=self.model,
                messages=hr,
                llm_engine=self,
                think=use_think,
                thinking_level=self.thinking_level,
                api_key=self.api_key
            )

        else:
            raise ValueError(
                f"Unsupported model provider: {self.provider}"
            )

        yield from engine.run()
