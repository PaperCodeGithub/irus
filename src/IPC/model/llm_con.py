import ollama

def llm_response(text: str, model: str = "qwen3.5:4b ") -> str:
    """Takes a prompt string, queries Ollama, and returns the text response."""
    if not text.strip():
        return ""
    
    response = ollama.generate(
        model=model,
        prompt=text,
        keep_alive=-1,  # Keeps the model loaded in memory for fast repeated calls
        think=False
    )
    return response["response"]