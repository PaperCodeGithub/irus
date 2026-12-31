import ollama
import json
import os
from google import genai
from google.genai import types
from dotenv import load_dotenv

load_dotenv()


class OllamaModelEngine:
    def __init__(
        self,
        model: str,
        messages: list,
        llm_engine,
        think: bool,
        keep_alive
    ):
        self.model = model
        self.messages = messages
        self.llm_engine = llm_engine
        self.think = think
        self.keep_alive = keep_alive
        
    def run(self):
        while True:
            tool_called = False
            refresh_tools = False

            stream = ollama.chat(
                model=self.model,
                messages=self.messages,
                tools=self.llm_engine.tools,
                think=self.think,
                keep_alive=self.keep_alive,
                options={"num_ctx": 16192},
                stream=True
            )

            for chunk in stream:
                message = chunk["message"]

                if message.get("content"):
                    yield {
                        "type": "text_delta",
                        "content": message["content"]
                    }

                if message.get("tool_calls"):
                    tool_called = True

                    self.messages.append(message)

                    for tool_call in message["tool_calls"]:
                        tool_result = yield {
                            "type": "tool_call",
                            "name": tool_call["function"]["name"],
                            "arguments": tool_call["function"]["arguments"]
                        }

                        if (isinstance(tool_result, dict) and tool_result.get("type") == "tool_result_set"):

                            self.messages.append({
                                "role": "tool",
                                "tool_name": tool_call["function"]["name"],
                                "content": json.dumps(tool_result)
                            })

                            self.messages.append({
                                "role": "system",
                                "content": (
                                    "MCP tool discovery is complete. The newly discovered tools "
                                    "are now available. Use them to continue the original request. "
                                    "Do not repeat tool discovery unless additional tools are needed."
                                )
                            })

                            refresh_tools = True
                            break

                        self.messages.append({
                            "role": "tool",
                            "tool_name": tool_call["function"]["name"],
                            "content": json.dumps(tool_result)
                        })

                    if refresh_tools:
                        break

            if refresh_tools:
                continue

            if not tool_called:
                yield {"type": "done"}
                break


class GeminiModelEngine:
    def __init__(
        self,
        model: str,
        messages: list,
        llm_engine,
        think: bool = False,
        thinking_level: str = "LOW",
        api_key: str | None = None,
    ):
        self.model = model
        self.messages = messages
        self.llm_engine = llm_engine
        self.think = think
        self.thinking_level = thinking_level

        resolved_key = api_key or os.getenv("GEMINI_API_KEY") or os.getenv("GOOGLE_API_KEY")
        if not resolved_key:
            raise ValueError(
                "Missing API key: set the GEMINI_API_KEY environment variable or pass api_key."
            )

        self.client = genai.Client(api_key=resolved_key)

    def _build_tools(self):
        """Converts Ollama/OpenAI-style tool schemas into Gemini FunctionDeclarations."""
        if not self.llm_engine.tools:
            return None

        declarations = []
        for tool in self.llm_engine.tools:
            fn = tool.get("function", tool)
            declarations.append(
                types.FunctionDeclaration(
                    name=fn["name"],
                    description=fn.get("description", ""),
                    parameters_json_schema=fn.get("parameters"),
                )
            )
        return [types.Tool(function_declarations=declarations)]

    def _format_contents(self):
        """Extracts system instructions and maps chat history into Gemini Content objects."""
        system_instructions = []
        contents = []

        for msg in self.messages:
            if isinstance(msg, types.Content):
                contents.append(msg)
                continue

            role = msg.get("role")
            content = msg.get("content", "")

            if role == "system":
                if content:
                    system_instructions.append(content)
            elif role == "user":
                contents.append(
                    types.Content(
                        role="user",
                        parts=[types.Part.from_text(text=content)],
                    )
                )
            elif role == "assistant":
                parts = []
                if content:
                    parts.append(types.Part.from_text(text=content))
                for tc in msg.get("tool_calls", []):
                    fn = tc["function"]
                    args = fn["arguments"]
                    if isinstance(args, str):
                        args = json.loads(args)
                    parts.append(
                        types.Part.from_function_call(name=fn["name"], args=args)
                    )
                if parts:
                    contents.append(types.Content(role="model", parts=parts))
            elif role == "tool":
                parsed_response = (
                    json.loads(content) if isinstance(content, str) else content
                )
                if not isinstance(parsed_response, dict):
                    parsed_response = {"result": parsed_response}

                contents.append(
                    types.Content(
                        role="user",
                        parts=[
                            types.Part.from_function_response(
                                name=msg["tool_name"],
                                response=parsed_response,
                            )
                        ],
                    )
                )

        sys_instruction = (
            "\n\n".join(system_instructions) if system_instructions else None
        )
        return sys_instruction, contents

    def run(self):
        while True:
            tool_called = False
            refresh_tools = False

            system_instruction, contents = self._format_contents()
            tools = self._build_tools()

            thinking_cfg = types.ThinkingConfig(
                thinking_level=self.thinking_level if self.think else "LOW"
            )

            config = types.GenerateContentConfig(
                system_instruction=system_instruction,
                tools=tools,
                thinking_config=thinking_cfg,
                automatic_function_calling=types.AutomaticFunctionCallingConfig(
                    disable=True
                ),
            )

            stream = self.client.models.generate_content_stream(
                model=self.model,
                contents=contents,
                config=config,
            )

            model_parts = []
            pending_tool_calls = []

            for chunk in stream:
                if not chunk.candidates:
                    continue

                candidate_content = chunk.candidates[0].content
                if not candidate_content or not candidate_content.parts:
                    continue

                for part in candidate_content.parts:
                    model_parts.append(part)

                    # Skip internal thought summaries; stream visible text deltas
                    if part.text and not getattr(part, "thought", False):
                        yield {
                            "type": "text_delta",
                            "content": part.text,
                        }

                    if part.function_call:
                        pending_tool_calls.append(part.function_call)

            if pending_tool_calls:
                tool_called = True

                # Append raw types.Content to preserve thought_signature on tool calls
                self.messages.append(
                    types.Content(role="model", parts=model_parts)
                )

                for fc in pending_tool_calls:
                    args = dict(fc.args) if fc.args else {}
                    tool_result = yield {
                        "type": "tool_call",
                        "name": fc.name,
                        "arguments": args,
                    }

                    if (
                        isinstance(tool_result, dict)
                        and tool_result.get("type") == "tool_result_set"
                    ):
                        self.messages.append({
                            "role": "tool",
                            "tool_name": fc.name,
                            "content": json.dumps(tool_result),
                        })

                        self.messages.append({
                            "role": "system",
                            "content": (
                                "MCP tool discovery is complete. The newly discovered tools "
                                "are now available. Use them to continue the original request. "
                                "Do not repeat tool discovery unless additional tools are needed."
                            ),
                        })

                        refresh_tools = True
                        break

                    self.messages.append({
                        "role": "tool",
                        "tool_name": fc.name,
                        "content": json.dumps(tool_result),
                    })

                if refresh_tools:
                    continue

            if not tool_called:
                yield {"type": "done"}
                break
