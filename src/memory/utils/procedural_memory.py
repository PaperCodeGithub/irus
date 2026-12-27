from pathlib import Path


class ProceduralMemory:
    def __init__(self, directory):
        self.directory = Path(directory)
        self.model_context = ""

    def load(self):
        self.directory.mkdir(parents=True, exist_ok=True)

        model_file = self.directory / "MODEL.md"
        model_file.touch(exist_ok=True)

        self.model_context = model_file.read_text(encoding="utf-8")

    def get_model_context(self):
        return self.model_context