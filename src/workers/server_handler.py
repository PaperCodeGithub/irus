
import json
import traceback

from memory.memory_engine import MemoryEngine
from workers.engine.LLMEngine import LLMEngine


class ServerHandler:
    def __init__(self):
        self.llm_engine = LLMEngine()
        self.memory = MemoryEngine()

    def initialize(self):
        try:
            self.memory.initialize_conv(
                database_name="data.db",
                table_name="episods"
            )

            return True

        except Exception:
            traceback.print_exc()
            self.shutdown()
            return False

    def handle(self, prompt):
        try:
            incoming_event = json.loads(prompt)
        except json.JSONDecodeError:
            traceback.print_exc()
            raise ValueError("Invalid JSON event")

        if not isinstance(incoming_event, dict):
            traceback.print_stack()
            raise ValueError("Invalid event received")

        event_type = incoming_event.get("type")

        if event_type == "initialize":
            #print("[IRUS] Received initialization configuration:")
            # print(json.dumps(incoming_event, indent=4))

            if not self.llm_engine.initialize(prompt):
                raise RuntimeError("LLM Engine initialization failed")

            return True

        elif event_type == "prompt":
            content = incoming_event.get("content")

            if not isinstance(content, str) or not content.strip():
                traceback.print_stack()
                raise ValueError("Invalid prompt content")

            if self.llm_engine.model is None:
                traceback.print_stack()
                raise RuntimeError("Model Engine has not been initialized")

            try:
                history = self.memory.get_context(content)
                self.memory.save_conv("user", content)

                generator = self.llm_engine.llm_response(
                    content,
                    history=history
                )

                return self.stream_response(generator)

            except Exception:
                traceback.print_exc()
                raise

        return False

    def stream_response(self, generator):
        response = ""

        try:
            event = next(generator)
            while True:
                if event["type"] == "text_delta":
                    response += event["content"]

                    yield event
                    event = generator.send(None)

                elif event["type"] == "tool_call":
                    tool_result = yield event

                    if not isinstance(tool_result, dict):
                        raise ValueError("Invalid tool result")

                    if tool_result.get("type") == "tool_result_set":
                        error = tool_result.get("error")

                        if isinstance(error, str):
                            error = json.loads(error)

                        if error:
                            tool_result["type"] = "tool_result"
                            event = generator.send(tool_result)
                        else:
                            result_data = tool_result.get("result", {})

                            if isinstance(result_data, str):
                                result_data = json.loads(result_data)

                            if not result_data.get("ok"):
                                raise RuntimeError(
                                    f"MCP tool discovery failed: {result_data}"
                                )

                            discovered_tools = json.loads(
                                result_data.get("content", "[]")
                            )

                            ollama_tools = self.llm_engine.convert_mcp_tools(discovered_tools)

                            self.llm_engine.append_tools(ollama_tools)

                            event = generator.send(tool_result)
                            
                    elif tool_result.get("type") == "tool_result":
                        event = generator.send(tool_result)

                    else:
                        raise ValueError("Unexpected event received")

                elif event["type"] == "error":
                    yield event
                    return

                elif event["type"] == "done":
                    self.memory.save_conv("assistant", response)
                    yield event
                    return

                else:
                    yield event
                    event = generator.send(None)

        except StopIteration:
            return

        except Exception:
            traceback.print_exc()
            raise

    def shutdown(self):
        if self.memory is not None:
            try:
                self.memory.close()
            except Exception:
                traceback.print_exc()
            finally:
                self.memory = None
