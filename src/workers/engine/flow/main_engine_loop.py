import ollama
import json


class OllamaModelEngine:
    def __init__(self, model: str, messages: list, tools: list, think: bool, keep_alive):
        self.model = model
        self.messages = messages
        self.tools = tools
        self.think = think
        self.keep_alive = keep_alive

    def run(self):
        while True:
            tool_called = False

            stream = ollama.chat(
                model=self.model,
                messages=self.messages,
                tools=self.tools,
                think=self.think,
                options={
                    "num_ctx": 8192
                },
                keep_alive=self.keep_alive,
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

                        self.messages.append({
                            "role": "tool",
                            "tool_name": tool_call["function"]["name"],
                            "content": json.dumps(tool_result)
                        })

            if not tool_called:
                yield {"type": "done"}
                break