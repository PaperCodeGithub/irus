
import ollama

tools = [
    {
        "type": "function",
        "function": {
            "name": "get_current_time",
            "description": "Get the current local date and time.",
            "parameters": {
                "type": "object",
                "properties": {},
                "required": []
            }
        }
    }
]

def llm_response(text: str, history: list = None, model: str = "qwen3.5:4b"):

    clean_text = text.strip()

    use_think = False

    if clean_text.startswith("/think"):
        use_think = True
        clean_text = clean_text.removeprefix("/think").strip()

    messages = []

    if history:
        for message in history:
            messages.append({
                "role": message["role"],
                "content": message["content"]
            })

    messages.append({
        "role": "user",
        "content": clean_text
    })

    if not clean_text:
        return


    try:
        stream = ollama.chat(
            model=model,
            messages=messages,
            tools=tools,
            think=use_think,
            keep_alive=-1,
            stream=True
        )

        for chunk in stream:
            message = chunk["message"]

            if message["content"]:
                yield {
                    "type": "text_delta",
                    "content": message["content"]
                }

            if message.get("tool_calls"):
                for tool_call in message["tool_calls"]:
                    yield {
                        "type": "tool_call",
                        "name": tool_call["function"]["name"],
                        "arguments": tool_call["function"]["arguments"]
                    }

        yield {"type": "done"}

    except Exception as e:
        yield {
            "type": "error",
            "message": str(e)
        }