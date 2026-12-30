import ollama
import json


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