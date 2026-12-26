import json

from workers.engine.util.text_stip import TextStrip
from workers.engine.util.history_retainer import HistoryRetainer
from workers.engine.flow.main_engine_loop import OllamaModelEngine

class LLMEngine:
    def __init__(self):
        self.model = None
        self.do_think = False
        self.keep_alive = -1
        self.tools = []

    def initialize(self, config):
        event = json.loads(config)

        if event.get("type") != "initialize":
            return False

        self.model = event["model"]["name"]
        self.do_think = event["model"]["think"]
        self.keep_alive = event["model"]["keep_alive"]
        self.tools = event["tools"]

        return True


    def llm_response(self, text: str, history: list = None):

        use_think = self.do_think
        
        tst = TextStrip(text=text)
        cmds, text = tst.strip()

        if not text:
            raise ValueError("received text is null")


        if "/think" in cmds:
            use_think = True


        hr = HistoryRetainer(history=history).retain(text)

        engine = OllamaModelEngine(
            model=self.model,
            messages=hr,
            tools=self.tools,
            think=use_think,
            keep_alive=self.keep_alive
        )

        yield from engine.run()