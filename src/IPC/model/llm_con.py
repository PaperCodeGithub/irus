import ollama

def llm_response(text: str, model: str = "qwen3.5:4b") -> str:
    clean_text = text.strip()
    if not clean_text:
        return ""

    use_think = False
    
    if clean_text.startswith("/think"):
        use_think = True
        clean_text = clean_text.removeprefix("/think").strip()

    response = ollama.generate(
        model=model,
        prompt=clean_text,
        think=use_think,
        keep_alive=-1
    )
    return response["response"]
