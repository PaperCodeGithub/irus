
import ollama


def llm_response(text: str, history: list = None, model: str = "qwen3.5:4b"):
    clean_text = text.strip()

    context = ""

    if history:
        for message in history:
            role = message["role"].upper()
            content = message["content"]
            context += f"{role}: {content}\n"

    context += f"USER: {clean_text}\nASSISTANT:"

    if not clean_text:
        return

    use_think = False

    if clean_text.startswith("/think"):
        use_think = True
        clean_text = clean_text.removeprefix("/think").strip()

    stream = ollama.generate(
        model=model,
        prompt=context,
        think=use_think,
        keep_alive=-1,
        stream=True
    )

    for chunk in stream:
        token = chunk["response"]

        if token:
            yield token
