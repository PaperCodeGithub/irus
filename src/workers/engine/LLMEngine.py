import json
from pprint import pprint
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

        
        hr = HistoryRetainer(history=history["history"]).retain(text)

        semantic_memories = history["semantic_memory"]["documents"]
        semantic_context = "\n".join(semantic_memories)

        if semantic_context:
            hr.insert(0, {
                "role": "system",
                "content": (
                    "Relevant information remembered about the user and previous "
                    "interactions:\n" + semantic_context
                )
            })

        procedural_context = history["procedural_memory"]

        if procedural_context:
            hr.insert(0, {
                "role": "system",
                "content": procedural_context
            })
        """
        print("\n========== IRUS MEMORY CONTEXT ==========")
        pprint(hr, sort_dicts=False, width=120)
        print("=========================================\n")
        """
        engine = OllamaModelEngine(
            model=self.model,
            messages=hr,
            tools=self.tools,
            think=use_think,
            keep_alive=self.keep_alive
        )

        yield from engine.run()