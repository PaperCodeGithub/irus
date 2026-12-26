import re

class TextStrip:
    def __init__(self, text: str):
        self.text = text

    def strip(self):
        cmds = re.findall(r"/(\w+)", self.text)
        clean_text = re.sub(r"/\w+", "", self.text).strip()

        return cmds, clean_text